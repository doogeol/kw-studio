# Drivers and device classes

How the ROM talks to its hardware, and how to add a driver. Which device a board has, and with which numbers, is the subject of
[devicetree.md](devicetree.md).

## The model

| Thing | What it is | Who writes it |
|---|---|---|
| **class** | a kind of device and the functions that all its drivers offer: `struct kw_<class>_ops` in `include/kw/drivers/<class>.h` | you |
| **driver** | the code for one IP: `drivers/<class>/<driver>.c` with one table of functions, `<driver>_api` | you |
| **binding** | which `compatible` the driver serves, and which properties become its configuration: `dts/bindings/<class>/<driver>.json` | you |
| **device** | `const struct kw_device`, 8 bytes in ROM: a pointer to the table (`api`) and one to the numbers of this device (`cfg`) | `scripts/kwdtgen.py`, for every node that the board enables |
| **role** | the device that does a job for the boot flow: `KW_DEV_BOOT_MMC`, `KW_DEV_BOOT_FLASH`, `KW_DEV_RECOVERY_UART`, `KW_DEV_WATCHDOG` | the board, below `chosen` |

The storage subsystem selects a role. On the reference board, reading the first block of the first slot follows this path.

    medium_read(1, 0, 1, dst)                         subsys/storage/rom_medium.c
      kw_flash_read(KW_HANDLE(BOOT_FLASH), 0, 0, dst)
        spi_nor_read(dev, ...)                       drivers/flash/spi_nor.c
          kw_spi_xfer(bus, 0x03)                     bus comes from dev->cfg
            xspi_xfer(bus, ...)                      drivers/spi/xspi.c
              wr32(c->base + DATA, ...)

Use `medium_open()`, `medium_read()` and `medium_close()` from boot code. An open first probes the selected medium.
A failed open leaves no active medium. Slot zero belongs to the stream and slots 1 through 4 belong to storage.
Closing an open medium idles the card or acknowledges a completed stream and clears the selection. A second close
does no I/O. A range must fit its slot even for a count of zero. An empty range then returns immediately.
A nonempty read requires an open medium, the layout configured for this board and the right kind of slot.
Rejection precedes the first watchdog service and all bus accesses. The eMMC protocol lives in
`subsys/emmc/mmc_core.c`. Only the controller-specific operations live in `drivers/mmc/`. The stream subsystem
owns UART initialisation, requests, replies and the final flush. The storage and eMMC code use the same
512-byte scratch buffer declared in `<kw/block.h>`. Neither protocol needs the boot policy header or the slot API.

The first block of slot 1 on SPI NOR fits the existing shared buffer. This example runs with the medium
closed on entry. Consume the bytes in `rom_blk` before the next read or device initialisation overwrites them.
An extra local array of 512 bytes would use half of the ROM stack. A successful read still needs image checks.

```c
#include <kw/block.h>
#include <kw/boot_share.h>
#include <kw/storage.h>

int read_slot1(void)
{
    int rc;

    if (medium_open(KW_MEDIUM_NOR))
        return -1;
    rc = medium_read(1, 0, 1, rom_blk);
    medium_close();
    return rc;
}
```

### Typed device selection

A fixed call can use `KW_HANDLE(BOOT_FLASH)` directly. A UART handle in that position is a C type error.
For a pointer supplied at run time, bind the exact board role before use. This example reads 512 bytes from
the first block of SPI NOR. It belongs at the class boundary inside the loader.

```c
#include <kw/typed.h>

int read_header(const struct kw_device *candidate, uint32_t block[128])
{
    kw_flash_t flash = kw_flash_bind(KW_HANDLE(BOOT_FLASH), candidate);
    if (!flash.slot || kw_flash_init(flash))
        return -1;
    return kw_flash_read(flash, 0, 0, (uint8_t *)block);
}
```

With the six ARM compilers in the README on all ten boards, `-fstack-usage` reports 8 bytes for `read_slot1`
and 16 for `read_header`. These are the functions' own stack frames. They exclude functions called from the
examples and any buffer supplied by the caller. See the stack measurements in the [README](../README.md#size).

The arguments after the flash handle are the first block of the slot, the block within the slot, and the
destination. These are block numbers, not byte offsets. The routine does not authenticate or start the image.

| Form | Check |
|---|---|
| `KW_HANDLE(NOR0)` | Named device on a board with label `nor0`. Its handle has the type of the selected class. |
| `KW_HANDLE(BOOT_FLASH)` | Board role. Slot zero means the role is absent. |
| `kw_flash_bind(expected, candidate)` | Require the exact expected registered address, including for a second device of the same class. |
| `kw_flash_unwrap(handle)` | Resolve a one-byte slot only for the expected class. Zero, a slot of a different class or an unknown slot returns a null pointer. |
| `KW_DEV_BOOT_FLASH` or another device pointer | Class operations compare the address with the generated devices before reading the pointer. A copied object fails this test. |

Slots start at 1 and follow enabled nodes in tree order, with each bus ahead of its children. Never persist them or
hand them to the next stage. The short generated list compiles to comparisons. A fixed role can fold to a constant.
Each device still occupies two pointers in ROM. No second pointer table, mutable registry or per-device allocation
is required. This protects against mistakes in device selection. Range checks remain necessary for each read.

For an invalid device the integer operations return -1, SPI transfer returns `KW_SPI_TIMEOUT` and void operations
make no access. The watchdog uses its fixed role and retains its no-device behaviour. The raw expression for an
absent role is `&kw_dev_absent`, an undefined symbol. Keep optional paths guarded by the corresponding
`KW_DT_BOOT_*` or `KW_DT_HAS_*` constant, especially for subsystems left out of the build.

`tools.handles` compiles matching and mismatched calls separately and verifies the API declarations.
T14 checks all 256 slots, copied objects and foreign pointers. T15 checks the watchdog and device access counts across failed open, close, reopen and slot selection.

## The classes

The headers in `include/kw/drivers/` say what each function promises. In short:

| Class | Functions | Drivers | What is easily missed |
|---|---|---|---|
| `mmc` | host: `init`, `set_clock`, `cmd`, `read512`, and the table `word`. Used by `mmc_core.c` only, which offers `kw_mmc_init()`, `kw_mmc_read()`, `kw_mmc_known()`, `kw_mmc_done()` to the ROM | `dw_mshc` (Synopsys DW MSHC), `dwcmshc` (Synopsys DWC_mshc) | `init` never waits for DAT0: a device cut off by a reset lets it go only when clocks come |
| `spi` | `init`, `cs`, `xfer` | `xspi` (PLACEHOLDER) | `xfer` returns `KW_SPI_TIMEOUT` when a byte does not finish, also when the block has no clock and every register reads 0 |
| `flash` | `init`, `read` | `spi_nor`, on a device of class `spi` | a controller that stops counts as "no chip" at once; no byte may follow one that was not finished, because the chip would take an address for a command |
| `serial` | `init`, `putc`, `getc`, `flush` | `xuart` (PLACEHOLDER) | `init` leaves the receiver empty, FIFO included; `flush` waits for "transmission complete", not for "room in the FIFO": the image that starts next, or the next attempt of the ROM, may set up the UART in its first instructions; `putc` writes nothing when the transmitter does not get ready |
| `watchdog` | `feed`, `arm`. Its users write `kw_wdt_feed()` and `kw_wdt_arm(s)` without a device, because every wait loop does | none: no real IP is known. `tests/emu/wdt/` has one with invented registers | without a watchdog both are empty and cost nothing |

There is no driver for clock gates, pins or the reset: what is not an IP with a node of its own is a *hook* of the SoC,
documented in `include/kw/rom.h`. The hosts call two of them, `soc_emmc_clock_on()` and `soc_emmc_glue()`.

## Rules for a driver

A driver includes `<kw/driver.h>` and its class header. It can use the hook defaults and bounded waits of the driver
environment. Boot policy, slot selection and the stream protocol stay outside the driver. The board generator
declares the expected type of each operation table in the header seen by the driver and by the device definition.
A mismatched table fails compilation even though the device stores an opaque pointer.

| Rule | Enforced by |
|---|---|
| Every function is `static` and called `<driver>_<name in the table>`; only `<driver>_api` is global. Tests find the functions under these names in `rom.elf` | `tools.build_checks` |
| A function takes everything that depends on the chip from `dev->cfg`, `const struct <driver>_cfg *`, which the generator declares from the binding | `scripts/check_names.py` refuses `KW_DT_<LABEL>_<MEMBER>`; `host.moved` and `host.moved_sdhci` run the drivers with other numbers than those of the reference chip, so that one written into the source shows. For a new driver add its node to `tests/harness/dts/moved.overlay` |
| The table has every member of its class: the class functions do not ask | `scripts/check_names.py` |
| Registers through `rd32()`, `wr32()` and the 8 and 16 bit forms, RAM through `ram_ptr()` | the host tests do not run otherwise |
| Every wait has a bound, `TMO(ms)`; a loop that can last longer than 1 ms calls `kw_wdt_feed()` | tests S9, S10, `host` |
| State is in static variables of the file: there is one device per driver | error E11 of the generator |
| A command to a medium is one of contract 3.1 and 3.2, none of which writes | `scripts/check_insn.py` |
| A driver that puts an address on the wires gets the first block of the slot and the block inside it, and checks both before its first access and before it adds them: `KW_ROM_LBA_FLOOR`, `KW_ROM_LBA_CEIL`, `KW_ROM_NOR_CEIL` | tests T12, T13 |
| Another device is used through its class, `kw_spi_xfer(bus, ...)`, never through its table; the functions behind `cmd` and `xfer`, which take any command, are not called inside their driver either | `scripts/check_insn.py` |
| An erratum is a property under `defines` of the binding, tested with a plain `if (KW_DT_<DRIVER>_ERRATUM_...)`: 0 bytes where it is absent | - |
| Every source has a binding or a class, and the reverse | `scripts/check_tree.py` |

An eMMC host has one more part: a header with its own command words, `HC_CMD17` and so on, and the table `word`, which names
them `[KW_MMC_CMD17] = HC_CMD17`. `mmc_core.c` names a command by its index, so it does not know the encoding of any host.

## A new driver, step by step

The example is a watchdog, with registers invented for this text. Every command below was run as printed, in the folder of the
project. To try it, use a copy.

**1. The driver.**

    mkdir -p drivers/watchdog dts/bindings/watchdog
    cat > drivers/watchdog/demo_wdt.c <<'END'
    /* kw-rom: watchdog of the example in doc/drivers.md, PLACEHOLDER: the registers are invented. */
    #include <kw/driver.h>
    #include <kw/drivers/watchdog.h>

    enum { FEED = 0x00, RUN = 0x04 };       /* write FEED: serve it; write n to RUN: start it with n seconds; read: 1 = it runs */

    static void demo_wdt_feed(const struct kw_device *dev)
    {
        const struct demo_wdt_cfg *c = dev->cfg;

        wr32(c->base + FEED, c->key);
    }

    static int demo_wdt_arm(const struct kw_device *dev, uint32_t s)
    {
        const struct demo_wdt_cfg *c = dev->cfg;

        if (s)
            wr32(c->base + RUN, s);
        return (int)rd32(c->base + RUN);
    }

    const struct kw_wdt_ops demo_wdt_api = { .feed = demo_wdt_feed, .arm = demo_wdt_arm };
    END

**2. The binding.** It turns the property `kw,feed-key` into the member `key` of `struct demo_wdt_cfg`.

    cat > dts/bindings/watchdog/demo_wdt.json <<'END'
    {
      "compatible": "kw,demo-wdt", "driver": "demo_wdt", "class": "watchdog", "source": "drivers/watchdog/demo_wdt.c",
      "cfg": [
        {"name": "base", "type": "u32", "reg": 0},
        {"name": "key", "type": "u16", "prop": "kw,feed-key", "default": 1, "min": 1}
      ]
    }
    END

**3. The size.** A class without a line in the budget file is an error of the build. This adds one for all watchdogs.

    echo '128   watchdog         drivers/watchdog/*.c' >> scripts/budget.txt

**4. A device.** The node belongs into the `soc.dtsi` of the chip, `status = "disabled"`, and a board enables it. Here a derived
board does both:

    mkdir boards/ref_m0_wdt
    cat > boards/ref_m0_wdt/board.cmake <<'END'
    # Board "ref_m0_wdt": ref_m0 with the watchdog of doc/drivers.md.
    set(KW_BOARD_BASE ref_m0)
    END
    cat > boards/ref_m0_wdt/board.dts <<'END'
    /* Board "ref_m0_wdt", PLACEHOLDER: ref_m0 with the watchdog of doc/drivers.md. */
    #include <ref_m0/board.dts>

    &soc { wdt0: watchdog@40080000 { compatible = "kw,demo-wdt"; reg = <0x40080000 0x1000>; kw,feed-key = <0x5A>; }; };
    / { chosen { kw,watchdog = &wdt0; }; };
    END

**5. Build.** A board can be built without a preset:

    cmake -S . -B build/ref_m0_wdt -G "Unix Makefiles" -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain/arm-none-eabi.cmake -DKW_BOARD=ref_m0_wdt
    cmake --build build/ref_m0_wdt -j2
    grep wdt0 build/ref_m0_wdt/gen/devicetree_generated.c

The last command shows what the generator made of the node:

    static const struct demo_wdt_cfg wdt0_cfg = { 0x40080000, 90 };
    const struct kw_device kw_dev_wdt0 = { &demo_wdt_api, &wdt0_cfg };

**6. Test.** The emulator stops at the first access to a register that nobody models. A `sim.py` beside the board or the SoC tells it
about the hardware ([GUIDE.md](GUIDE.md), section 3). The tests have a model of a watchdog with just these registers, and
compare flag 2 of the information block with it; for another IP the `sim.py` brings a model of its own.

    cat > boards/ref_m0_wdt/sim.py <<'END'
    """Board "ref_m0_wdt": the watchdog of doc/drivers.md in the emulator tests."""


    def devices(rig):
        rig.watchdog(0x40080000)
    END
    ctest --test-dir build/ref_m0_wdt --output-on-failure -R 'sim|build_checks'

Test S10 always uses the watchdog of `tests/emu/wdt/`, which starts with a period of 50 ms: it shows that the ROM serves any
watchdog in time.

A driver of class `serial`, `spi` or `mmc` replaces one whose model the tests have; the models in `tests/emu/devices.py` and
`tests/models/` then change with it.

## Replacing the SPI controller or the UART

`xspi` and `xuart` are placeholders for IPs that nobody has named yet. For the real ones: steps 1 and 2 with a file, a
`compatible` and a binding of their own, then change the `compatible` and the properties of the node `spi0` or `uart0` in the
`soc.dtsi` of the chip. Keep the labels: every board uses them. Neither the boot flow nor the flash driver changes. The
placeholders can stay for the reference chip: a driver that no enabled node names is not compiled.

## A new class

Choose a lower-case C identifier for the class. Add an entry in `dts/bindings/classes.json` (type of the table, header, common sources and members), the header in
`include/kw/drivers/` with the table and one inline function per operation, and, if the boot flow uses the device, a line in
`ROLES` of `scripts/kwdtgen.py`. An operation that the ROM does not use has no place in a table: nobody could test it.
The generator creates the class identifier, typed handle and lookup entries. Check registration before
dereferencing the device in each class operation. Add the corresponding typed calls and compile tests.
