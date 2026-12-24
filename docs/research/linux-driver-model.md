# Linux driver model and subsystem interfaces: reference for a very light re-implementation (kw-rtos)

Phase "Research", topic `linux-driver-model`. Written 2026-12-23.
Reader: engineers/agents who will design and implement the kw-rtos driver layer without re-reading Linux.

## 0. How to read these notes

| Tag | Meaning |
|---|---|
| **[V Sx]** | Read in a fetched primary source during this session. `Sx` is the source key from section 1 (D = rendered documentation page, H = file of the kernel source tree). |
| **[V*]** | Read through a summarising fetch tool (lower fidelity than reading the raw page). |
| **[M]** | From memory, not confirmed in a source this session. Treat as unverified. |
| **[R]** | Read in the kw-rtos repository (branch `feature/kw-rtos-restructure`, baseline `b9f68d3`) this session. |
| **[P]** | Measured this session on a scratch prototype kept outside the repository (arm-none-eabi-gcc 13.3.1, `-Os -mthumb -ffunction-sections -fdata-sections`, Cortex-M0 and Cortex-M3). |
| **[D]** | Design proposal by the author of these notes. Not a Linux fact and not a user decision. |

Rules followed: no Linux source text is reproduced. Structure, member, function and macro **names** and numeric constants are cited as interface facts; every description is in my own words. All pseudo-C in section 3 is my own design.

Linux version of everything tagged [V]: documentation site `docs.kernel.org` labelled **7.4.0**, and `git.kernel.org` `torvalds/linux.git` at a tree whose top `Makefile` says VERSION 7, PATCHLEVEL 4, SUBLEVEL 0, no EXTRAVERSION [V H0]. Names differ in older kernels; four renames matter when reading older code or older tutorials:

| Older name (as used in the task text) | Name in 7.4.0 | Source |
|---|---|---|
| `clk_ops.round_rate` | not a member any more; `determine_rate` does the rounding. Consumer `clk_round_rate()` still exists | [V D19], [V H5] |
| `mmc_host_ops.hw_reset` | `card_hw_reset` (older name is [M]) | [V H7] |
| `i2c_algorithm.master_xfer` | `xfer` (`master_xfer` kept as a deprecated alias in a union) | [V D25] |
| `i2c_algorithm.reg_slave` / `unreg_slave` | `reg_target` / `unreg_target` (old names deprecated aliases) | [V D25] |

## 1. Sources actually fetched

How: pages of `docs.kernel.org` and plain files of `git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git/plain/...` were fetched with `curl` to standard output and read as text (nothing was stored on disk). Two non-kernel pages (Z1, R1) were read through a summarising fetch tool. Both kernel locations serve the current development head, not a pinned release: on 2026-12-23 both said 7.4.0. Anyone re-checking a constant later should expect the files to have moved on (the header that used to hold all device-ID tables, for example, is already split into `include/linux/device-id/*.h` in this tree).

### 1.1 Rendered documentation (base URL `https://docs.kernel.org/`, version label 7.4.0, fetched 2026-12-23)

| Key | Path | Page title | Used for |
|---|---|---|---|
| D1 | `driver-api/driver-model/overview.html` | The Linux Kernel Device Model | purpose, embedding of `struct device`, sysfs |
| D2 | `driver-api/driver-model/bus.html` | Bus Types | `bus_type`, `match`, device/driver lists |
| D3 | `driver-api/driver-model/device.html` | The Basic Device Structure | registration, reference counts, attributes |
| D4 | `driver-api/driver-model/driver.html` | Device Drivers | probe / remove / sync_state contracts, deferred probe |
| D5 | `driver-api/driver-model/binding.html` | Driver Binding | binding flow, driver override |
| D6 | `driver-api/driver-model/platform.html` | Platform Devices and Drivers | platform bus |
| D7 | `driver-api/driver-model/devres.html` | Devres - Managed Device Resource | devres, overhead numbers |
| D8 | `driver-api/driver-model/design-patterns.html` | Device Driver Design Patterns | state container, `container_of()` |
| D9 | `driver-api/infrastructure.html` | Device drivers infrastructure | kernel-doc of `struct bus_type`, `device_driver`, `device`, `class`, `enum probe_type`, platform helpers |
| D10 | `driver-api/basics.html` | Driver Basics | `module_init` / `module_exit` |
| D11 | `devicetree/usage-model.html` | Linux and the Devicetree | `compatible`, device population |
| D12 | `filesystems/vfs.html` | Overview of the Linux Virtual File System | `struct file_operations`, file object |
| D13 | `driver-api/misc_devices.html` | Miscellaneous Devices | `misc_register` |
| D14 | `core-api/kernel-api.html` | (kernel API reference) | char device registration functions |
| D15 | `driver-api/ioctl.html` | ioctl based interfaces | ioctl conventions |
| D16 | `driver-api/pm/devices.html` | Device Power Management Basics | system sleep phases |
| D17 | `driver-api/pm/types.html` | (PM types reference) | kernel-doc of `struct dev_pm_ops` |
| D18 | `power/runtime_pm.html` | Runtime Power Management Framework for I/O Devices | runtime PM |
| D19 | `driver-api/clk.html` | The Common Clk Framework | `clk_core`, `clk_ops`, locking |
| D20 | `driver-api/dmaengine/client.html` | DMA Engine API Guide | consumer flow |
| D21 | `driver-api/dmaengine/provider.html` | DMAengine controller documentation | provider ops |
| D22 | `driver-api/mmc/index.html`, `driver-api/mmc/mmc-async-req.html` | MMC/SD/SDIO card support; MMC Asynchronous Request | `pre_req` / `post_req` |
| D23 | `i2c/summary.html` | Introduction to I2C and SMBus | terminology |
| D24 | `i2c/slave-interface.html` | Linux I2C slave interface description | target (slave) events |
| D25 | `driver-api/i2c.html` | (I2C kernel-doc reference) | `i2c_algorithm`, `i2c_driver`, `i2c_client`, quirks, timings |
| D26 | `i2c/writing-clients.html` | Implementing I2C device drivers | transfer functions |
| D27 | `i2c/fault-codes.html` | (I2C/SMBus fault codes) | error conventions |
| D28 | `i2c/dev-interface.html` | (I2C character device interface) | `/dev/i2c-N` |
| D29 | `spi/spi-summary.html` | Overview of Linux kernel SPI support | controller / protocol split, controller methods |
| D30 | `driver-api/spi.html` | (SPI kernel-doc reference) | `spi_controller`, `spi_device`, `spi_transfer`, `spi_message` |
| D31 | `spi/spidev.html` | (SPI character device interface) | `/dev/spidevB.C` |
| D32 | `driver-api/mtd/spi-nor.html` | SPI NOR framework | SFDP-first policy |
| D33 | `driver-api/serial/driver.html` | Low Level Serial API | `uart_ops`, locking |
| D34 | `watchdog/watchdog-kernel-api.html` | The Linux WatchDog Timer Driver Core kernel API | `watchdog_device`, `watchdog_ops` |
| D35 | `watchdog/watchdog-api.html` | The Linux Watchdog driver API | user-visible behaviour |
| D36 | `timers/timekeeping.html` | Clock sources, Clock events, sched_clock() and delay timers | timekeeping |
| D37 | `driver-api/device-io.html` | Bus-Independent Device Accesses | `readl` / `writel` families |
| D38 | `kernel-hacking/hacking.html` | (kernel hacking guide) | `EXPORT_SYMBOL`, `try_module_get`, `__init` |

Not found on 2026-12-23 (HTTP 404): `driver-api/driver-model/class.html`, `driver-api/spmi.html`, `driver-api/regmap.html`, `core-api/regmap.html`, `driver-api/regmap/index.html`. SPMI and regmap are therefore documented here from their header files (H11, H14).

### 1.2 Kernel source tree files (read for names and constants only; base URL `https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git/plain/`)

| Key | Files | Used for |
|---|---|---|
| H0 | `Makefile` | version 7.4.0 |
| H1 | `include/linux/init.h`, `include/linux/module.h` | initcall levels |
| H2 | `drivers/base/platform.c`, `drivers/base/dd.c`, `drivers/base/core.c` | platform match order, probe sequence, deferred probe, shutdown order |
| H3 | `include/linux/device-id/{of,platform,i2c,spi,spmi,amba}.h` | ID table layouts and sizes |
| H4 | `include/uapi/asm-generic/ioctl.h`, `include/linux/miscdevice.h`, `include/uapi/linux/major.h` | ioctl encoding, misc device |
| H5 | `include/linux/clk.h`, `include/linux/clk-provider.h` | clock consumer API, flag values, basic clock types |
| H6 | `include/linux/dmaengine.h`, `drivers/dma/{amba-pl08x.c,pl330.c,arm-dma350.c,of-dma.c}` | DMA structures, enums, which ops real drivers fill |
| H7 | `include/linux/mmc/host.h`, `include/linux/mmc/core.h`, `include/linux/mmc/mmc.h`, `drivers/mmc/core/core.c` (function header comments only), first lines and line counts of `drivers/mmc/host/{dw_mmc.c,sdhci-of-dwcmshc.c,sdhci.c}` and of `drivers/mmc/core/{mmc.c,mmc_ops.c,block.c}`, `drivers/mmc/host/Kconfig`, directory listings of `drivers/mmc/core` and `drivers/mmc/host` (the `/tree/` view of the same repository) | MMC host interface, request objects, command numbers, driver identities and sizes |
| H8 | `include/uapi/linux/i2c.h`, `include/linux/i2c.h` | `i2c_msg`, flags, target events |
| H9 | `include/uapi/linux/spi/spi.h`, `include/linux/spi/spi-mem.h`, `drivers/spi/spi-mem.c`, `include/linux/mtd/spi-nor.h`, `include/linux/mtd/mtd.h`, `drivers/mtd/spi-nor/{sfdp.c,sfdp.h,core.c}` | SPI mode bits, spi-mem, SPI NOR opcodes, SFDP |
| H10 | `include/linux/serial_core.h`, `include/uapi/asm-generic/termios.h`, `include/linux/tty_port.h` | `uart_port`, modem bits |
| H11 | `include/linux/spmi.h`, `drivers/spmi/spmi.c`, `include/dt-bindings/spmi/spmi.h` | SPMI |
| H12 | `include/uapi/linux/watchdog.h` | watchdog ioctl numbers and flags |
| H13 | `include/linux/clockchips.h`, `include/linux/clocksource.h` | clock event device, clock source |
| H14 | `include/linux/regmap.h`, `drivers/base/regmap/regmap.c` (one function header comment), `drivers/base/regmap/regmap-spmi.c` | regmap |
| H15 | `include/linux/bitfield.h`, `include/linux/bits.h`, `include/vdso/bits.h`, `include/linux/iopoll.h` | bit helpers, polling helpers |
| H16 | `include/linux/pm.h` | PM helper macros, events, runtime status enum |
| H17 | `include/linux/platform_device.h`, `include/linux/device/driver.h`, `include/linux/ioport.h` | registration macros, `struct resource` |
| H18 | `drivers/amba/bus.c`, `include/linux/amba/bus.h` | PrimeCell identification |
| H19 | `include/linux/fs.h`, `include/linux/poll.h`, `include/uapi/linux/eventpoll.h` | `struct file`, poll |
| H20 | `drivers/clk/clk.c`, `drivers/clk/clk-conf.c` | device tree property names of clocks |

### 1.3 Other

| Key | URL | Used for |
|---|---|---|
| Z1 | `https://docs.zephyrproject.org/latest/kernel/drivers/index.html` (Zephyr "latest") | contrast: read-only `config` / `api`, RAM `data` [V*] |
| R1 | `https://www.rt-thread.io/document/site/programming-manual/device/device/` | contrast: `rt_device_ops` = init, open, close, read, write, control [V*] |

Local files read (tag [R]): the kw-rtos sources and build outputs under `kw-rtos/` (headers in `include/kw/`, `port/armv7m/kw_board.h`, `examples/modules/`, sizes of `build/arm/smp_demo.elf` and `build/mod/modhost.elf`); the orchestrator's design frame `design/FRAME.md` (read late in the session; section 3 was then aligned with it); the sibling research notes `research/zephyr-structure.md` (only its sections 2.5, 3.1, 3.4 and 3.5, for consistency).

## 2. Findings

### 2.1 Driver model core

#### 2.1.1 The objects

| Object | What it represents | Members in 7.4.0 (names only) | Source |
|---|---|---|---|
| `struct bus_type` | A kind of bus (PCI, USB, I2C, SPI, the pseudo "platform" bus). One static object per bus kind. Owns the list of devices and the list of drivers of that kind and knows how to compare them. | `name`, `dev_name`, `bus_groups`, `dev_groups`, `drv_groups`, `match`, `uevent`, `probe`, `sync_state`, `remove`, `shutdown`, `irq_get_affinity`, `online`, `offline`, `suspend`, `resume`, `num_vf`, `dma_configure`, `dma_cleanup`, `pm`, `driver_override` (21 members) | [V D9], [V D2] |
| `struct device` | One device instance. Never used bare: it is embedded in a bus-specific structure (`platform_device`, `i2c_client`, `spi_device`, ...). | about 45 members, among them `kobj`, `parent`, `p`, `init_name`, `type`, `bus`, `driver`, `platform_data`, `driver_data`, `mutex`, `links`, `power`, `pm_domain`, DMA fields, `of_node`, `fwnode`, `devt`, `id`, `devres_lock`, `devres_head`, `class`, `groups`, `release`, `flags` | [V D9] |
| `struct device_driver` | One driver as a whole (not one instance). Statically allocated. Embedded in a bus-specific driver structure (`platform_driver`, `i2c_driver`, ...). | `name`, `bus`, `owner`, `mod_name`, `suppress_bind_attrs`, `probe_type`, `of_match_table`, `acpi_match_table`, `probe`, `sync_state`, `remove`, `shutdown`, `suspend`, `resume`, `groups`, `dev_groups`, `pm`, `coredump`, `p`, `p_cb` | [V D9], [V D4] |
| `struct class` | A functional view ("all disks", "all watchdogs") independent of how the device is connected. Mainly gives user space a stable naming and attribute place. | `name`, `class_groups`, `dev_groups`, `dev_uevent`, `devnode`, `class_release`, `dev_release`, `shutdown_pre`, `ns_type`, `namespace`, `get_ownership`, `pm` | [V D9] |

Facts worth keeping in mind:

- The bus layer works with the generic fields; a driver normally gets the bus-specific structure and converts with `container_of()`. The generic part is embedded (one allocation per device) and need not be the first member of the bus-specific structure; that is intentional, to discourage plain casts between the two views [V D1].
- `struct device_driver` must have at least `name` and `bus` set; every callback is optional [V D4].
- Devices are reference counted (`get_device` / `put_device`); the device goes away when the count reaches zero, and the allocator's `release` callback frees it [V D3], [V D9].
- Per-device driver state is reached through `driver_data` (`dev_set_drvdata` / `dev_get_drvdata`); board-specific information handed to the driver travels in `platform_data` [V D4], [V D9].

#### 2.1.2 Binding: how a driver and a device meet

1. A bus driver (or platform/board code, or the device tree scanner) registers a device: it is appended to the bus's device list [V D5].
2. A driver registers itself: it is appended to the bus's driver list [V D5].
3. Either event triggers matching. For a new device the driver list is walked; for a new driver the device list is walked and every device without a driver is tried, so one driver can bind many devices [V D5], [V D2].
4. The bus's `match(dev, drv)` decides. It returns a positive value when the driver can handle the device and zero when it cannot; it may return an error, and `-EPROBE_DEFER` queues the device for a later attempt [V D9]. ID formats and comparison rules are entirely bus specific [V D2].
5. On a match the core sets `dev->driver` and calls probe. If the bus has its own `probe` it is called (and usually forwards to the driver's bus-specific probe); otherwise `drv->probe` [V H2].
6. Around probe the core also does: check that the device's suppliers are ready (device links), bind pin configuration, configure DMA through the bus, create sysfs links, activate the PM domain; after success it adds the driver's attribute groups and marks the device bound [V H2].
7. On a probe failure the core undoes all of that [V H2] and every managed resource of the device (devres) is released [V D7].
8. Unbinding calls `remove`. It happens when the device disappears, when the driver module is unloaded, during reboot, and in other cases [V D4], [V D5].

Return value conventions of probe as implemented in the core [V H2]:

| Return | Meaning to the core |
|---|---|
| 0 | bound |
| `-ENODEV`, `-ENXIO` | "this driver does not want this device": quiet, not an error |
| `-EPROBE_DEFER` | a dependency is missing: retry later (2.1.9) |
| other negative | matched but failed: logged as an error |

#### 2.1.3 Callback contracts

| Callback | Contract | Source |
|---|---|---|
| `probe(dev)` | Runs in task context, with the bus lock held and the driver partially bound. Must verify the device is present and is a supported version, allocate and initialise the per-device state, initialise the hardware, and store the state pointer. Returns 0 when bound. On failure it must have released everything it took. If it needs to defer it should do so as early as possible, and it must not defer after it has registered child devices (endless loop risk). | [V D4] |
| `remove(dev)` | Unbind. Free what belongs to this device. If the hardware is still present, quiesce it and leave it in a low-power state. | [V D4] |
| `shutdown(dev)` | Called at system shutdown to quiesce the device. The core walks its global device list backwards (so, in effect, the most recently registered devices first). | [V D9], [V H2] |
| `sync_state(dev)` | Called once when all consumers of this device have probed. Lets a provider (regulator, clock, IOMMU) keep the boot loader's configuration until its consumers have taken over. First attempt at late initcall time. | [V D4] |
| `suspend(dev, state)` / `resume(dev)` in `device_driver` | Old style. New code puts its callbacks in `pm` (2.3). | [V D4], [V D16] |

`enum probe_type` lets a driver ask for asynchronous probing (`PROBE_DEFAULT_STRATEGY`, `PROBE_PREFER_ASYNCHRONOUS`, `PROBE_FORCE_SYNCHRONOUS`) to shorten boot [V D9]. Not relevant for a small RTOS.

#### 2.1.4 The platform bus

The platform bus is a pseudo-bus for devices that cannot be discovered: on-chip peripherals addressed directly by the CPU [V D6]. This is the only bus kind kw-rtos really has for its on-chip IP.

| Item | Content | Source |
|---|---|---|
| `struct platform_device` | `name` (used for matching), `id` (instance number, -1 when there is only one), `dev`, `num_resources`, `resource` (array of address ranges and IRQs) | [V D6] |
| Device name | `name` + "." + `id`; just `name` when `id` is -1 | [V D6] |
| `struct platform_driver` | `probe(pdev)`, `remove(pdev)` (returns nothing), `shutdown(pdev)`, `suspend`, `resume`, `driver`, `id_table`, `prevent_deferred_probe`, `driver_managed_dma` | [V D6] |
| `struct resource` | `start`, `end`, `name`, `flags`, `desc`, tree links (`parent`, `sibling`, `child`). Type in `flags`: I/O port 0x100, memory 0x200, register offset 0x300, IRQ 0x400, DMA line 0x800, bus number 0x1000 | [V H17] |
| Resource helpers | `platform_get_resource(pdev, type, n)`, `platform_get_irq(pdev, n)`, `platform_get_irq_byname`, `devm_platform_ioremap_resource(pdev, n)` | [V D9] |
| Registration macros | `module_platform_driver(drv)` expands to an init function that registers and an exit function that unregisters; `builtin_platform_driver(drv)` is the same without the exit part | [V H17] |
| `platform_driver_probe(drv, probe)` | For devices known not to be hot-pluggable: the probe function may live in the discardable init section, which reduces the run-time footprint; the driver is then never probed again later | [V D6] |

Match order of the platform bus (first hit wins) [V H2]:

1. a driver override set for the device (only the named driver may bind);
2. device tree: the driver's `of_match_table` against the node's `compatible` list;
3. ACPI IDs;
4. the driver's `id_table` (name strings);
5. plain string comparison of the device name with the driver name.

Who creates platform devices: board/platform setup code registers them early; drivers register later (at their initcall or at module load). A driver that creates its own device is a discouraged "legacy" style, because it removes the separation between describing hardware and driving it [V D6]. Extra board information that address ranges and IRQs cannot express is passed in `platform_data`; clocks are associated with the device by setup code so that `clk_get(&pdev->dev, name)` finds them [V D6].

"Early platform devices" exist for things needed before the normal driver model is up (an early console): a restricted probe that must be careful with memory allocation and interrupts [V D6].

#### 2.1.5 Device tree matching

- A device tree node with a `compatible` property is assumed to be a device. `compatible` is a list of strings ordered from the most specific to the most generic, so that a generic driver can bind when no specific one exists [V D11].
- Nodes at the root and children of nodes that are "simple memory mapped buses" become platform devices (`of_platform_populate`). Children of other bus controllers (I2C, SPI, ...) are **not** platform devices: the controller's driver registers them as devices of its own bus when it probes [V D11].
- `struct of_device_id` is `name[32]`, `type[32]`, `compatible[128]` and a `data` pointer: **192 bytes of character arrays plus one pointer per table entry** (196 bytes on a 32-bit target) [V H3]; tables end with an all-zero entry [M]. This layout is not usable on a 16 KB ROM / 128 KB code RAM target.
- Other ID tables for comparison [V H3]: `platform_device_id` = `name[24]` + one word of driver data; `i2c_device_id` = `name[20]` + word; `spi_device_id` = `name[32]` + word; `spmi_device_id` = `name[32]` + word; `amba_id` = `id`, `mask`, `data`.
- The `data` pointer of the matching entry is how one driver supports several variants of an IP [V H3] (retrieved with a helper such as `device_get_match_data` [M]).
- Provider/consumer links also come from the tree: clock consumers use the properties `clocks` and `clock-names` and providers `#clock-cells`; DMA consumers use `dmas` and `dma-names` and providers `#dma-cells`; boot-time clock setup uses `assigned-clocks`, `assigned-clock-parents`, `assigned-clock-rates` [V H20], [V H6].

#### 2.1.6 AMBA / PrimeCell identification (relevant to PL080 and DMA-330 / PL330)

Arm PrimeCell peripherals are handled by a separate "amba" bus that matches on a hardware ID instead of a string [V D11], [V H18]:

- The bus reads four peripheral-ID bytes from the last 0x20 bytes of the register region and four component-ID bytes from the last 0x10 bytes, one byte (the low 8 bits) per 32-bit register, least significant byte first [V H18]. For the usual 4 KB region that is offsets 0xFE0..0xFEC and 0xFF0..0xFFC (the 4 KB size itself is the common case, not stated in the fetched file: [M]).
- Component ID of a PrimeCell: `0xB105F00D` [V H18].
- Peripheral ID fields as decoded by Linux: part number bits 11:0, designer bits 19:12, revision bits 23:20, configuration bits 31:24 [V H18].
- A driver lists `{id, mask}` pairs; it matches when `(hardware id & mask) == id` [V H3].
- IDs used by the upstream drivers: PL080 `0x00041080` mask `0x000FFFFF`; PL081 `0x00041081` mask `0x000FFFFF`; PL330 `0x00041330` mask `0x000FFFFF` [V H6].

Use for kw-rtos: reading the ID registers in `probe` is a cheap presence check for PL080 and DMA-330 ([D]; confirm the offsets against the Arm TRMs, which another research topic covers).

#### 2.1.7 Driver entry points and initcall levels

- `module_init(fn)`: the function runs once at boot when the code is built in, or when the module is inserted. `module_exit(fn)`: runs at module removal and has no effect when built in. One of each per module [V D10]. Without an exit function a module cannot be unloaded [V D38].
- Built-in initialisation is ordered by "initcall levels": the function pointer is placed in a level-specific linker section and the boot code runs the sections in order [V H1], [V D38].

| Level | Macro | Section id | Notes | Source |
|---|---|---|---|---|
| early | `early_initcall` | `early` | runs before SMP bring-up; built-in code only | [V H1] |
| 0 | `pure_initcall` | 0 | only initialises variables that could not be initialised statically; built-in only | [V H1] |
| 1 | `core_initcall` | 1 | | [V H1] |
| 2 | `postcore_initcall` | 2 | | [V H1] |
| 3 | `arch_initcall` | 3 | | [V H1] |
| 4 | `subsys_initcall` | 4 | bus and subsystem cores typically register here [M] | [V H1] |
| 5 | `fs_initcall` | 5 | | [V H1] |
| - | `rootfs_initcall` | `rootfs` | between 5 and 6 | [V H1] |
| 6 | `device_initcall` | 6 | **`module_init` of built-in code maps to this level** | [V H1] |
| 7 | `late_initcall` | 7 | | [V H1] |

Each numbered level from 1 to 7 also has a `_sync` variant with section ids `1s` .. `7s` [V H1]; it runs after the plain entries of the same level (intended for waiting on that level's asynchronous work: [M]). In a loadable module every one of these macros degrades to `module_init` [V H1]. Functions and data marked `__init` / `__initdata` are discarded after boot [V D38].

The levels are a coarse ordering tool only. Order inside a level follows link order [M], and the real dependency problem is handled by deferred probe (2.1.9).

#### 2.1.8 Modules: exported symbols and owner counts

- `EXPORT_SYMBOL(sym)` makes a kernel symbol usable from loadable modules; variants restrict by licence or namespace [V D38]. Modules are linked against these names at load time ([M] for the mechanism; another research topic covers dynamic linking).
- Most registerable structures (`file_operations`, drivers, ops tables) have an `owner` member set to the module. Before calling into a module the core takes a reference (`try_module_get`) and drops it afterwards (`module_put`); a module with a non-zero count, or whose exported symbols are used by another module, cannot be removed [V D38].
- Linux has no stable binary interface between kernel and modules: a module is built for one kernel build ([M]). kw-rtos wants the opposite (modules survive firmware updates), so this part of Linux is a counter-example, not a model.

#### 2.1.9 Deferred probe

Problem: the kernel does not always know dependencies, so a driver can be probed before the provider of a resource it needs (clock, GPIO, regulator) [V H2].

Mechanism [V H2], [V D4]: probe returns `-EPROBE_DEFER`; the device goes on a pending list; every successful probe of any driver moves all pending devices to an active list, and a work queue probes them again. A configurable deferred-probe timeout exists [V H2] (its exact effect on waiting consumers is [M]). A driver may be probed many times, so everything it did before deferring must be undone each time.

Cost: lists and a work queue in the core, repeated probing at boot, and the requirement that every probe is fully reversible. For a fixed SoC whose dependency order is known at build time this buys nothing.

#### 2.1.10 devres (managed resources)

- A per-device list of small allocations, each with a release function. Everything on the list is released automatically when the driver detaches and when probe fails, in addition to explicit release [V D7].
- Purpose: failure paths of probe and remove paths are the least tested code of a driver and leak; with devres the error path is just "return the error" [V D7].
- Cost stated by the document: 16 bytes of bookkeeping per entry on 32-bit machines (three pointers rounded up to 64-bit alignment); a group marker is 8 pointers [V D7]. It needs a dynamic allocator.
- The document lists managed (`devm_*`) variants for roughly 30 resource families (clock, DMA, GPIO, I2C, I/O mapping, IRQ, ...) [V D7].

kw-rtos has no dynamic allocation and its devices do not go away, so devres has nothing to manage.

#### 2.1.11 sysfs, kobject, uevent, class

Every device, driver and bus appears as a directory in a virtual file system; attributes are files with `show` / `store` callbacks; adding or removing a device emits an event to user space so that device nodes can be created and modules loaded [V D1], [V D3], [V D4]. `struct device` starts with a `kobject` for this purpose [V D9]. All of this exists to serve a general-purpose user space and hot-plug; none of it is needed to drive hardware.

#### 2.1.12 Two patterns worth keeping

1. **State container** [V D8]: never keep per-device state in file-scope variables; allocate one state structure per bound device and pass its pointer to every function and to the interrupt handler. This makes a driver work for several instances.
2. **Embedding and `container_of()`** [V D8], [V D1]: a generic object (device, clock hardware, work item) is a member of the driver's own structure, and the driver gets from the generic pointer to its structure by subtracting the member offset. This is how Linux gets "inheritance" without extra pointers.

### 2.2 Character devices

#### 2.2.1 Objects

| Object | Role | Source |
|---|---|---|
| `struct file` | One *open* of a file (POSIX "open file description"). Relevant members: `f_op` (operations), `f_flags` (open flags such as non-blocking), `f_mode`, `f_pos` (position), `private_data` (free for the driver), `f_inode`, a reference count | [V D12], [V H19] |
| `struct file_operations` | The table of methods of an open file. For a device node the file system's table is replaced by the driver's when the node is opened, and then the driver's `open` is called | [V D12] |
| `struct cdev` + device number | Connects a range of (major, minor) numbers to one `file_operations` table | [V D14] |
| `struct miscdevice` | Shortcut for "one driver, one node": the shared major 10 with a dynamically assigned minor | [V D13], [V H4] |

#### 2.2.2 `file_operations` members relevant to a device driver [V D12]

| Member | Called for | Notes |
|---|---|---|
| `owner` | - | module pinning (2.1.8) |
| `open(inode, file)` | every open | the place to set `private_data` to the device state |
| `release(inode, file)` | when the **last** reference to the open file is dropped | not once per `close()` of a duplicated descriptor |
| `flush(file, id)` | every `close()` | |
| `read(file, buf, count, *pos)` | `read()` | returns bytes transferred or a negative error; `buf` is a user-space pointer |
| `write(file, buf, count, *pos)` | `write()` | same |
| `read_iter` / `write_iter` | vectored and asynchronous I/O | |
| `llseek(file, offset, whence)` | `lseek()` | |
| `unlocked_ioctl(file, cmd, arg)` | `ioctl()` | no global lock is held; the driver does its own locking |
| `compat_ioctl` | 32-bit caller on a 64-bit kernel | |
| `poll(file, table)` | `select()` / `poll()` | reports readiness and optionally registers the caller for wake-up |
| `mmap`, `fsync`, `fasync`, ... | | not needed for a small RTOS |

The table has more than 30 members in 7.4.0 [V D12]. All methods are called without locks held unless stated otherwise [V D12].

`poll` mechanism: the driver calls `poll_wait(file, wait_queue, table)` for each wait queue that can signal a change and returns a mask of ready events; event bits include `EPOLLIN` 0x001, `EPOLLPRI` 0x002, `EPOLLOUT` 0x004, `EPOLLERR` 0x008, `EPOLLHUP` 0x010 [V H19] (the way the core then sleeps on those queues is [M]).

#### 2.2.3 Registration

| Function | Effect | Source |
|---|---|---|
| `register_chrdev_region(first, count, name)` / `alloc_chrdev_region(&dev, baseminor, count, name)` | reserve a fixed / dynamically chosen range of device numbers | [V D14] |
| `cdev_init(cdev, fops)`, `cdev_add(cdev, dev, count)` | attach the operations; the device is live as soon as `cdev_add` returns | [V D14] |
| `cdev_del(cdev)` | no new opens; files that are already open **stay usable and their methods can still be called** | [V D14] |
| `misc_register(misc)` / `misc_deregister(misc)` | one call instead of the three above. `minor` = 255 (`MISC_DYNAMIC_MINOR`) asks for any free minor. Members: `minor`, `name`, `fops`, `parent`, `this_device`, `groups`, `nodename`, `mode`. On open the core stores the `miscdevice` pointer in `private_data`, so the driver needs no `open` just for that | [V D13], [V H4] |

Major numbers seen: memory devices 1, tty 4, misc 10 [V H4].

#### 2.2.4 ioctl conventions [V D15], [V H4]

| Field of the 32-bit command | Bits | Content |
|---|---|---|
| `nr` | 7:0 | command number inside the group |
| `type` | 15:8 | group ("magic"), often an ASCII letter |
| `size` | 29:16 (14 bits in the generic layout) | `sizeof` the argument structure |
| `dir` | 31:30 | 0 none, 1 caller writes (data into the driver), 2 caller reads |

- Macros `_IO`, `_IOW`, `_IOR`, `_IOWR` build the number [V D15].
- Return 0 on success and a negative error otherwise; an unknown command returns `-ENOTTY` [V D15].
- Argument structures should use fixed-width types, no pointers, no implicit padding, natural alignment [V D15].
- The recommended structure is that a **subsystem** implements the ioctl handler once, and calls subsystem-specific driver callbacks with ordinary kernel pointers, so that all drivers of a class behave the same [V D15].

#### 2.2.5 Who implements `file_operations` in practice

In Linux a hardware driver rarely implements `file_operations` itself. The class core does it once and the hardware driver fills the class operations table:

| Class | Node | Read / write | ioctl examples | Source |
|---|---|---|---|---|
| serial | `/dev/ttyS*` (tty layer on top of serial core) | byte stream | terminal settings, modem lines | [V D33] for the layering; node name [M] |
| I2C bus | `/dev/i2c-N` | one plain read or write message to the address selected before | `I2C_SLAVE` (choose target address), `I2C_RDWR` (combined transfer), `I2C_FUNCS` | [V D28] |
| SPI device | `/dev/spidevB.C` | half-duplex, chip select released between calls | `SPI_IOC_MESSAGE` (multi-segment, full duplex), mode / bits / speed getters and setters | [V D31] |
| watchdog | `/dev/watchdog`, `/dev/watchdogN` | open starts it, any write pings it | keep-alive, set/get timeout, time left | [V D34], [V D35] |
| flash, eMMC | MTD character device, block device | data at a position | erase, geometry | [M] |

This is the most important structural lesson for kw-rtos: **the file operations (open, close, read, write, ioctl) are written once per class, not once per driver.**

### 2.3 Power management

#### 2.3.1 System sleep [V D16], [V D17]

`struct dev_pm_ops` has **23 callbacks**: `prepare`, `complete`, `suspend`, `resume`, `freeze`, `thaw`, `poweroff`, `restore`, the `_late` / `_early` pair of each of the four suspend-like and resume-like operations, the `_noirq` pair of each, and `runtime_suspend`, `runtime_resume`, `runtime_idle` [V D17]. `freeze` / `thaw` / `poweroff` / `restore` exist only for hibernation (suspend to disk).

Phases for suspend to RAM:

| Order | Phase | Direction through the device hierarchy | What a driver does |
|---|---|---|---|
| 1 | `prepare` | parents first | stop registering new children; do not change the power state |
| 2 | `suspend` | children first | stop I/O, optionally save registers, optionally arm wake-up |
| 3 | `suspend_late` | children first | save state; runtime PM is already disabled |
| 4 | `suspend_noirq` | children first | device interrupt handlers are disabled; final register save and power-down |
| 5 | `resume_noirq` | parents first | undo 4, before handlers run again |
| 6 | `resume_early` | parents first | undo 3 |
| 7 | `resume` | parents first | back to normal operation |
| 8 | `complete` | children first | undo 1 |

Rules:

- The order is the device hierarchy, and the hierarchy order is the **registration order**: a child is never registered, probed or resumed before its parent, and never suspended after it [V D16].
- Only one set of callbacks is used per device and phase, chosen in this priority: PM domain, device type, class, bus; the driver's own set is used when the chosen subsystem has none for that phase (subsystem callbacks normally call the driver's) [V D16].
- An error from any suspend callback aborts the transition and the core resumes what it had already suspended. Errors from resume callbacks are only logged [V D16], [V D17].
- A driver must cope with hardware that was reset while the system slept; the document names a full re-initialisation as the way to handle it and calls this possibly the hardest part [V D16].
- Simple drivers: quiesce in `suspend`, then power off as far as possible; on resume reinitialise completely [V D16].
- Helper macros build the table (`DEFINE_SIMPLE_DEV_PM_OPS`, `SYSTEM_SLEEP_PM_OPS`, `RUNTIME_PM_OPS`), and `pm_ptr` / `pm_sleep_ptr` turn the table pointer into NULL when PM is configured out, so the callbacks can be discarded [V H16].

#### 2.3.2 Runtime PM [V D18]

- Idea: a device that is not in use is suspended while the system keeps running.
- State per device: status (`active`, `suspending`, `suspended`, `resuming`; the enum also has an invalid and a blocked value [V H16]), a **usage counter**, a counter of active children, an enabled/disabled flag, an allowed/forbidden flag (user-space control).
- Callbacks: `runtime_suspend` (after it returns 0 the device will not be accessed; it need not really be powered down), `runtime_resume` (after it returns 0 the device must be fully usable), `runtime_idle` (optional; "may I suspend now?").
- Return codes of `runtime_suspend`: `-EBUSY` / `-EAGAIN` mean "stay active"; any other error is treated as fatal and blocks further runtime PM of that device until the status is set by hand.
- Guarantees given by the core: the callbacks of one device never run in parallel with each other (idle excepted); suspend only when the usage count is 0 and no child is active; resume only when suspended.
- Usage pattern: at probe, declare the real state (`pm_runtime_set_active`) and then `pm_runtime_enable`; around hardware access `pm_runtime_get_sync` / `pm_runtime_resume_and_get` and `pm_runtime_put`; optional auto-suspend delay so that bursts of activity do not toggle power; undo in `remove`.
- Initially runtime PM is disabled and the status is `suspended`, whatever the hardware state is; helpers return `-EACCES` while disabled.
- The helper list has more than 50 functions.

### 2.4 Subsystems: provider side, consumer side, flow

Each subsection has the same shape: provider interface, consumer interface, call flow, then "kw-rtos: keep / drop" ([D]).

#### 2.4.1 Common clock framework (CCF)

**Three parts** [V D19]: (1) the consumer API on an opaque `struct clk` handle; (2) the framework core, which keeps one `struct clk_core` per clock with the tree topology and the accounting; (3) the provider: a hardware-specific structure that embeds a `struct clk_hw` and comes with a `struct clk_ops` table. The core never knows registers; the provider never does accounting.

What the core keeps per clock (`clk_core`) [V D19]: `name`, `ops`, `hw`, current `parent`, array of possible `parents`, `num_parents`, cached `rate`, requested rate, `flags`, `enable_count`, `prepare_count`, `protect_count`, `min_rate`, `max_rate`, accuracy, phase, duty cycle, child lists, list of consumer handles, notifier count, reference count. Judging by the member list this is on the order of a hundred bytes of RAM per clock (my estimate, not a figure from the document).

**Provider table `struct clk_ops`** (25 members in 7.4.0) [V D19]:

| Operation | Context | Contract |
|---|---|---|
| `prepare` / `unprepare` | may sleep; framework's prepare lock (a mutex) held | do the slow part of turning a clock on (PLL lock wait, clock controlled over a slow bus); must not return before the clock is fully prepared |
| `enable` / `disable` | **atomic, must not sleep**; framework's enable lock (a spinlock) held | gate on/off; `enable` returns only when a valid clock is present at the consumer |
| `is_prepared`, `is_enabled` | | read the state back from hardware; optional (the counters are used otherwise) |
| `unprepare_unused`, `disable_unused` | | variants called only by the framework's "switch off unused clocks" pass, for clocks that need special handling there |
| `recalc_rate(hw, parent_rate)` | | compute the present output rate from the register state and the parent rate; 0 when unknown; optional but recommended |
| `determine_rate(hw, request)` | | closest rate the clock can produce for a wanted rate, optionally choosing a parent as well |
| `set_rate(hw, rate, parent_rate)` | | program it; `rate` is normally the result of `determine_rate` |
| `set_parent(hw, index)` / `get_parent(hw)` | | mux control; the parent is an 8-bit index into the parent array; `get_parent` is mandatory when there is more than one parent |
| `set_rate_and_parent` | | for hardware that must change both at once |
| `save_context` / `restore_context` | | for power-off of the clock controller |
| `recalc_accuracy`, `get_phase` / `set_phase`, `get_duty_cycle` / `set_duty_cycle`, `set_spread_spectrum` | | rarely needed properties |
| `init` / `terminate`, `debug_init` | | provider set-up that the framework needs for a correct view; not for setting rate or parent |

Which operations a clock of a given kind must provide [V D19]: gate: `enable`, `disable`, `is_enabled`; rate-changeable: `recalc_rate`, `determine_rate`, `set_rate`; mux: `set_parent`, `get_parent`.

Framework flags (name, bit) [V D19 names], [V H5 values]: `CLK_SET_RATE_GATE` 0, `CLK_SET_PARENT_GATE` 1, `CLK_SET_RATE_PARENT` 2 (propagate a rate request one level up), `CLK_IGNORE_UNUSED` 3, `CLK_GET_RATE_NOCACHE` 6, `CLK_SET_RATE_NO_REPARENT` 7, `CLK_GET_ACCURACY_NOCACHE` 8, `CLK_RECALC_NEW_RATES` 9, `CLK_SET_RATE_UNGATE` 10, `CLK_IS_CRITICAL` 11 (never gate), `CLK_OPS_PARENT_ENABLE` 12, `CLK_DUTY_CYCLE_PARENT` 13.

Ready-made provider types [V H5]: fixed rate, gate (register + bit index), divider, mux, fixed factor, fractional divider, multiplier, composite (mux + divider + gate in one clock [M for the composition]). Most SoC clock drivers are tables of these [M].

Locking [V D19]: two **global** locks. The enable lock is a spinlock held around `enable` / `disable`, so `clk_enable()` may be called from atomic context. The prepare lock is a mutex held around everything else. The framework is re-entrant: an operation of one clock may call the clock API for another. A register shared between an "enable" operation and a "prepare" operation needs the driver's own lock.

**Consumer API** [V H5]:

| Function | Meaning |
|---|---|
| `clk_get(dev, id)` / `clk_put(clk)`; `devm_clk_get*` | look up the clock named `id` for this device (through `clock-names` in the device tree, [V H20] for the property) |
| `clk_prepare(clk)` / `clk_unprepare(clk)` | sleepable half |
| `clk_enable(clk)` / `clk_disable(clk)` | atomic half; `clk_prepare` must have been called first [V D19] |
| `clk_prepare_enable(clk)` / `clk_disable_unprepare(clk)` | both halves in order; on an enable failure the prepare is undone |
| `clk_get_rate(clk)` | current rate in Hz |
| `clk_round_rate(clk, rate)` | what would I get if I asked for `rate` |
| `clk_set_rate(clk, rate)` | change it |
| `clk_set_parent` / `clk_get_parent`, `clk_set_rate_range` / `_min_` / `_max_`, `clk_rate_exclusive_get`, rate-change notifiers, bulk variants | less common |

Typical consumer sequence in a driver's probe: get, prepare+enable, read the rate to compute a divider; in remove (or runtime suspend): disable+unprepare [M].

Unused clocks are switched off late in boot unless the kernel is told not to [V D19].

**kw-rtos: keep / drop** [D]

| Keep | Drop |
|---|---|
| A clock framework with fixed clocks and generic gate / divider / mux clocks described as const data (register, shift, width): the frame's "register-described" clocks, which are what Linux's ready-made provider types are [V H5] | the generic clock tree built at run time, `clk_core`, orphans, re-parenting on rate change |
| `enable` / `disable` with a use count per gate (1 byte each) so that two consumers can share a clock | the prepare / enable split (all on-chip, nothing sleeps; a PLL lock wait can poll) |
| `get_rate` (walk the const description: source, mux, divider) | cached rates, notifiers, accuracy, phase, duty cycle, spread spectrum |
| `set_rate` only for the few programmable nodes (PLL, a baud or SD clock divider) | `determine_rate` negotiation up the tree |
| "critical" flag = never gated | name strings and lookup by name: use build-time numeric clock ids |
| optional: gate unused clocks once at the end of boot | debugfs, sysfs |

#### 2.4.2 DMA engine

**Hardware model used by the framework** [V D21]: a controller has channels (the things that copy) and request lines (wires from peripherals that ask for data). Any channel may serve any request line in general. Per chunk of work the controller needs: source and destination address, whether each address increments or stays fixed (a device FIFO), the transfer width (bytes per beat), the burst size (beats without interruption), and the length. Scatter-gather is either done by hardware walking a table or linked list of such chunks, or emulated in software. Peripherals normally do not raise requests until their own driver enables it.

**Provider object `struct dma_device`** [V D21], [V H6]:

- Description: `channels` (list), `chancnt`, `cap_mask` (transaction types), `src_addr_widths` and `dst_addr_widths` (bit masks of supported widths), `directions` (bit mask), `max_burst`, `residue_granularity` (0 descriptor, 1 segment, 2 burst: how fine the "bytes left" report is), `descriptor_reuse`, `copy_align`, `dev`.
- Operations:

| Operation | Context | Contract |
|---|---|---|
| `device_alloc_chan_resources` / `device_free_chan_resources` | may sleep | first claim / last release of a channel |
| `device_prep_dma_memcpy` | may be interrupt context; must not sleep | build a transaction descriptor for memory to memory |
| `device_prep_slave_sg` | same | peripheral transfer from/to a scatter list (a single buffer is a list of one) |
| `device_prep_dma_cyclic` | same | ring buffer of a given length, divided into periods, that repeats until explicitly stopped (typical use: audio) [V D20], [V D21]; the callback is called each time one period's worth of bytes has been transferred [V H6] |
| `device_prep_interleaved_dma`, `device_prep_peripheral_dma_vec`, `device_prep_config_sg`, `device_prep_dma_memset(_sg)`, `device_prep_dma_xor` / `_xor_val` / `_pq` / `_pq_val`, `device_prep_dma_interrupt` | same | other transaction types (2-D copies, RAID parity, fill, dummy interrupt) |
| `device_config(chan, config)` | | store a `dma_slave_config` for **later** transfers of this channel; peripheral transfers only |
| `device_issue_pending(chan)` | may be interrupt context | start the first queued transaction if the channel is idle; on each completion continue with the next |
| `device_tx_status(chan, cookie, state)` | may be interrupt context | state of one transaction and the bytes left (`state` may be NULL) |
| `device_pause` / `device_resume` | | stop and continue without losing data, immediately |
| `device_terminate_all(chan)` | atomic allowed, also from a completion callback; must not sleep | drop everything on the channel; aborted transfers get **no** callback; may return before the hardware has really stopped |
| `device_synchronize(chan)` | may sleep | wait until terminated transfers and running callbacks are really over |
| `device_caps`, `device_router_config`, `device_release` | | minor |

Each prepare function returns a `dma_async_tx_descriptor` (members: `cookie`, `flags`, `phys`, `chan`, `tx_submit`, `desc_free`, `callback`, `callback_result`, `callback_param`, metadata fields) [V H6]. `tx_submit` only puts the descriptor on the pending queue [V D21].

Transaction type capabilities [V D21]: `DMA_MEMCPY`, `DMA_XOR`, `DMA_XOR_VAL`, `DMA_PQ`, `DMA_PQ_VAL`, `DMA_MEMSET`, `DMA_INTERRUPT`, `DMA_PRIVATE`, `DMA_ASYNC_TX`, `DMA_SLAVE`, `DMA_CYCLIC`, `DMA_INTERLEAVE`, `DMA_COMPLETION_NO_ORDER`, `DMA_REPEAT`, `DMA_LOAD_EOT`.

**`struct dma_slave_config`** [V H6]: `direction` (kept for compatibility; the direction argument of the prepare call is the one that counts [V D20], [V D21]), `src_addr`, `dst_addr` (the peripheral FIFO address on the relevant side), `src_addr_width`, `dst_addr_width`, `src_maxburst`, `dst_maxburst`, `src_port_window_size`, `dst_port_window_size`, `device_fc` (true when the peripheral, not the DMA controller, is the flow controller; peripheral channels only), `peripheral_config`, `peripheral_size`.

| Enumeration | Values in declaration order | Source |
|---|---|---|
| transfer direction | memory to memory (0), memory to device (1), device to memory (2), device to device (3), none (4) | [V H6] |
| bus width | undefined 0, then the width in bytes: 1, 2, 3, 4, 8, 16, 32, 64, 128 | [V H6] |
| status | complete (0), in progress (1), paused (2), error (3), out of order (4) | [V H6] |
| residue granularity | descriptor 0, segment 1, burst 2 | [V H6] |

**Consumer flow** [V D20]:

1. `dma_request_chan(dev, name)`: get a channel, exclusive until `dma_release_channel()`; which controller and request line it is comes from the device tree (`dmas` / `dma-names` [V H6]) or a board table.
2. `dmaengine_slave_config(chan, &config)`: FIFO address, widths, bursts.
3. `dmaengine_prep_slave_sg(...)` or `dmaengine_prep_dma_cyclic(...)` etc.: returns a descriptor; the consumer then sets the completion callback and its argument. The buffer must already be mapped for DMA and stay mapped until completion.
4. `dmaengine_submit(desc)`: queues it and returns a cookie. The descriptor now belongs to the engine.
5. `dma_async_issue_pending(chan)`: **only now** does the transfer start. On completion the next queued one starts and the callback runs.

Rules [V D20], [V D21]: the callback runs from the engine's deferred context (a tasklet), not from the hard interrupt handler; for peripheral and cyclic transfers the callback may prepare and submit the next transfer or terminate the channel, so the provider must not hold a lock while calling it. Stopping: `dmaengine_terminate_sync()` (may sleep, waits) or `dmaengine_terminate_async()` followed later by `dmaengine_synchronize()` before buffers are freed. Progress: `dma_async_is_tx_complete()` / status with residue; many controllers only report reliably when paused or stopped. The provider document itself notes that deferring the start of the next transfer to a tasklet leaves the channel idle for a scheduling latency and recommends starting the next transfer in the interrupt handler [V D21].

What real drivers fill in [V H6]:

| Upstream driver | Lines | Capabilities | Operations set |
|---|---|---|---|
| `amba-pl08x.c` (PL080 / PL081) | 3070 | memcpy, peripheral, cyclic | config, prep memcpy, prep slave sg, prep cyclic, issue pending, tx status, pause, resume, terminate all, synchronize, free channel resources; residue granularity "segment" for memcpy |
| `pl330.c` (DMA-330) | 3280 | memcpy, peripheral, cyclic, private | alloc/free channel resources, config, prep memcpy, prep slave sg, prep cyclic, issue pending, tx status, pause, terminate all; residue granularity "burst"; directions device-to-memory and memory-to-device |
| `arm-dma350.c` (DMA-350, compatible `arm,dma-350`) | 669 | memcpy, memset | alloc/free channel resources, prep memcpy, prep memset, issue pending, tx status, pause, resume, terminate all, synchronize |

There is no DMA-250 driver in `drivers/dma` of this tree (the directory has `arm-dma350.c` only) [V H6]. The line counts are the warning: the Linux drivers carry descriptor management, channel virtualisation and scatter-list handling ([M] for what exactly fills those lines) that a small RTOS should not port.

**kw-rtos: keep / drop** [D]

| Keep | Drop |
|---|---|
| a channel handle = (controller device, channel index), claimed statically in the board description | run-time channel allocation, filters, routers |
| a per-channel configuration: direction, peripheral address, width, burst, request line (this is `dma_slave_config` minus the rarely used members) | the direction member duplicated in two places, port windows, metadata |
| **one** start call that programs and starts a single contiguous transfer (steps 3 to 5 collapsed) | descriptors, cookies, pending queues, `submit` versus `issue_pending`, descriptor reuse |
| cyclic mode only if a UART/audio user needs it (optional slot) | scatter lists, interleaved, XOR/PQ, memset, `DMA_INTERRUPT` |
| stop (synchronous), residue query | separate async terminate + synchronize, pause/resume (unless a consumer needs them) |
| completion callback, documented to run in interrupt context, allowed to start the next transfer | tasklets, IOMMU, scatter-list mapping |
| a light map / unmap pair around a transfer for cache maintenance on CPUs with a data cache (the frame's `kw_dma_map()` / `unmap()`); Linux likewise requires the buffer to be mapped before the prepare call and until completion [V D20] | the general DMA mapping API (bounce buffers, DMA masks, coherent allocations) |

#### 2.4.3 MMC

**Layers** [V H7 for the file names; behaviour summary partly [M]]:

| Layer | Linux location | Job |
|---|---|---|
| core | `drivers/mmc/core/`: `core.c`, `host.c`, `bus.c`, `mmc.c` (eMMC initialisation), `mmc_ops.c` (command helpers), `sd.c`, `sd_ops.c`, `sdio*.c`, `pwrseq*.c`, `slot-gpio.c`, `regulator.c`, `quirks.h` | card state machine: power up, identify, read CSD / EXT_CSD, choose bus width and timing, tuning, re-tuning, error handling. Talks to hardware only through `mmc_host_ops` |
| block ("card") driver | `drivers/mmc/core/block.c`, `queue.c` | turns block-layer requests into MMC requests (optional set-block-count, read/write multiple, data, stop), partitions including boot partitions and RPMB |
| host drivers | `drivers/mmc/host/`. Two different Synopsys blocks have two different drivers: `dw_mmc.c` (its header calls it the "Synopsys DesignWare Multimedia Card Interface driver"; the configuration help says "DesignWare Mobile Storage IP") with glue files (`dw_mmc-pltfm.c` and SoC-specific ones); and `sdhci-of-dwcmshc.c` ("Synopsys DesignWare Cores Mobile Storage Host Controller", "DWC MSHC") which sits on the generic SDHCI layer `sdhci.c` + `sdhci-pltfm.c`. `cqhci-core.c` is the command-queue engine | registers, interrupts, DMA, clocking |

Size of the Linux implementation, as a warning against porting it [V H7] (source lines): `core/core.c` 2448, `core/mmc.c` 2503, `core/mmc_ops.c` 1154, `core/block.c` 3438, `host/dw_mmc.c` 3530, `host/sdhci.c` 5038, `host/sdhci-of-dwcmshc.c` 2840.

**`struct mmc_host_ops`** [V H7]:

| Operation | Contract |
|---|---|
| `request(host, mrq)` | start one request and return; when the hardware is done the driver calls `mmc_request_done(host, mrq)` |
| `request_atomic` | same but callable from atomic context |
| `pre_req` / `post_req` | optional pair: prepare the *next* request (for example map its buffer for DMA) while the current one runs; `post_req` releases, and is also called with an error to undo a `pre_req` [V H7], [V D22] |
| `set_ios(host, ios)` | apply bus settings (table below). `ios->clock` may be 0, which means "stop the clock"; some controllers must really gate it |
| `get_ro` | write-protect switch: 0 writable, 1 read-only, "not supported" error if absent |
| `get_cd` | card detect: 0 absent, 1 present, "not supported" error if absent |
| `enable_sdio_irq`, `ack_sdio_irq` | SDIO only |
| `init_card` | quirk hook |
| `start_signal_voltage_switch` | change signalling voltage |
| `card_busy` | is the card holding data line 0 low |
| `execute_tuning(host, opcode)` | find the sampling point; the tuning command differs between SD (19) and eMMC HS200 (21) [V H7 for the numbers] |
| `prepare_hs400_tuning`, `execute_hs400_tuning`, `hs400_prepare_ddr`, `hs400_downgrade`, `hs400_complete`, `hs400_enhanced_strobe` | hooks around the HS400 switch sequence |
| `prepare_sd_hs_tuning`, `execute_sd_hs_tuning`, `select_drive_strength`, `init_sd_express`, `uhs2_control` | SD-specific |
| `card_hw_reset` | pulse the eMMC reset pin |
| `card_event`, `multi_io_quirk` | minor |

The comment in the header warns that `set_ios`, `get_ro` and `get_cd` may sleep and may be slow, so they must not be used in fast paths [V H7].

**`struct mmc_ios`** [V H7]:

| Member | Values |
|---|---|
| `clock` | Hz; 0 = off |
| `vdd` | bit number of the selected supply range |
| `power_delay_ms`, `power_off_delay_us` | supply settling times |
| `bus_mode` | open drain 1, push-pull 2 |
| `chip_select` | don't care 0, high 1, low 2 (SPI mode) |
| `power_mode` | off 0, up 1, on 2, undefined 3 |
| `bus_width` | 1 bit = 0, 4 bit = 2, 8 bit = 3 |
| `timing` | legacy 0, MMC high speed 1, SD high speed 2, UHS SDR12..DDR50 3..7, MMC DDR52 8, MMC HS200 9, MMC HS400 10, further SD Express / UHS-II values 11..16 |
| `signal_voltage` | 3.3 V = 0, 1.8 V = 1, 1.2 V = 2 |
| `drv_type` | B 0, A 1, C 2, D 3 |
| `enhanced_strobe` | boolean (HS400ES) |

**Request objects** [V H7]:

| Object | Members |
|---|---|
| `mmc_command` | `opcode`, `arg`, `resp[4]`, `flags` (expected response and command type), `retries`, `error`, `busy_timeout` (ms), `data`, `mrq` |
| `mmc_data` | `timeout_ns`, `timeout_clks`, `blksz`, `blocks`, `blk_addr`, `error`, `flags` (write = bit 8, read = bit 9), `bytes_xfered`, `stop`, `mrq`, `sg`, `sg_len`, `sg_count`, `host_cookie` |
| `mmc_request` | `sbc` (set-block-count command sent first for multi-block transfers), `cmd`, `data`, `stop`, completion objects, `done` callback, `host`, `cap_cmd_during_tfr`, `tag` |

Response flags in `mmc_command.flags` [V H7]: response present = bit 0, 136-bit response = bit 1, CRC valid expected = bit 2, busy may follow = bit 3, response echoes the opcode = bit 4; command type in bits 6:5 (addressed without data 0, addressed with data 1, broadcast 2, broadcast with response 3). R1 = present + CRC + opcode; R1b = R1 + busy; R2 = present + 136 + CRC; R3 = present only.

Error meaning inside the MMC layer [V H7]: timeout = the card did not answer in time; illegal sequence = CRC error, wrong opcode in the response or bad end bit; invalid argument = the host cannot do this request; no medium = empty slot.

Command numbers Linux uses for eMMC [V H7 `include/linux/mmc/mmc.h`]: 0 go idle, 1 send operating conditions, 2 all send CID, 3 set relative address, 6 switch, 7 select card, 8 send EXT_CSD, 9 send CSD, 12 stop transmission, 13 send status, 16 set block length, 17 / 18 read single / multiple, 21 HS200 tuning block, 23 set block count, 24 / 25 write single / multiple, 35 / 36 / 38 erase group start / end / erase.

Host description read by the core [V H7]: `f_min`, `f_max`, `f_init`, `ocr_avail` (supported voltages), `caps`, `caps2`, `max_seg_size`, `max_segs`, `max_req_size`, `max_blk_size`, `max_blk_count`, `max_busy_timeout`.

Capability bits (name, bit) [V H7]: in `caps`: 4-bit data 0, MMC high speed 1, SPI only 4, 8-bit data 6, non-removable 8, host waits while the card is busy 9, 1.8 V DDR 12, R1b cannot be replaced by R1 22, command-23 30, hardware reset 31. In `caps2`: full power cycle 2, HS200 1.8 V 5, HS400 1.8 V 15, no write-protect pin 18, no SDIO commands during initialisation 19, HS400 enhanced strobe 20, no SD commands during initialisation 21, no MMC commands during initialisation 22, command queue engine 23.

Functions a host driver calls [V H7]: `devm_mmc_alloc_host`, `mmc_of_parse`, `mmc_add_host`, `mmc_remove_host`, `mmc_request_done`, `mmc_detect_change`, `mmc_send_tuning`. Functions the upper layers call: `mmc_wait_for_req` (start and wait), `mmc_wait_for_cmd`, `mmc_start_request`, `mmc_pre_req` / `mmc_post_req` [V H7], [V D22].

**kw-rtos: keep / drop** [D]

| Keep | Drop |
|---|---|
| the three-way split: `subsys/emmc` (card protocol) on top of a host operations table, with a thin block adapter above | SD and SDIO protocol files, card detect, write protect, SDIO interrupt, UHS-II, SD Express |
| host ops: `request` (synchronous: returns when the command and its data are done), `set_ios`, `card_busy`, `hw_reset`; `execute_tuning` only if HS200 is required | asynchronous `request` + `request_done`, `pre_req` / `post_req`, `request_atomic`, HS400 hooks, drive-strength selection, command queueing, inline crypto |
| a small `ios`: clock, bus width, timing, power, (signal voltage) | regulators, power sequencing framework, voltage switch if the board is fixed 1.8 V |
| command + optional data in two small structures with the same response-type flags idea | scatter lists (one contiguous buffer), block-layer queue, retune timer |
| raw block read / write / erase and access to boot partitions (needed by BL0 / BL1 for raw images) | partition table parsing, RPMB unless required |
| the same host ops usable by a polling loop without interrupts (boot loaders) | |

#### 2.4.4 I2C

Terminology [V D23]: the node that starts transfers is the **controller** (in the code: "adapter" or "bus"); the node that answers is the **target** (in the code: "client"). "Master" and "slave" are the old words and are being replaced. Linux itself can act as a target if the controller hardware supports it.

**Provider: `struct i2c_algorithm`** [V D25]:

| Operation | Contract |
|---|---|
| `xfer(adap, msgs, num)` | execute `num` messages as one combined transfer; returns the number of messages done or a negative fault code |
| `xfer_atomic` | same without sleeping (for use very late in shutdown, e.g. to switch off a PMIC); optional |
| `smbus_xfer`, `smbus_xfer_atomic` | native SMBus transactions; if absent the core emulates SMBus with `xfer` |
| `functionality(adap)` | bit mask of what the adapter can do |
| `reg_target(client)` / `unreg_target(client)` | enable / disable target mode with this client's address (only when target support is configured) |

**`struct i2c_msg`** [V H8]: `addr` (16 bit), `flags` (16 bit), `len` (16 bit), `buf` (pointer).

| Flag | Value | Meaning |
|---|---|---|
| `I2C_M_RD` | 0x0001 | read from the target (otherwise write) |
| `I2C_M_TEN` | 0x0010 | 10-bit address |
| `I2C_M_DMA_SAFE` | 0x0200 | buffer may be used for DMA (kernel only) |
| `I2C_M_RECV_LEN` | 0x0400 | first received byte is the length |
| `I2C_M_NO_RD_ACK` | 0x0800 | protocol mangling |
| `I2C_M_IGNORE_NAK` | 0x1000 | protocol mangling |
| `I2C_M_REV_DIR_ADDR` | 0x2000 | protocol mangling |
| `I2C_M_NOSTART` | 0x4000 | no repeated START before this message |
| `I2C_M_STOP` | 0x8000 | force a STOP after this message |

The names and values are [V H8]; the header only says which functionality bit each flag requires, so the one-line meanings of `RECV_LEN`, `NOSTART` and `STOP` above are [M].

Functionality bits [V H8]: plain I2C 0x01, 10-bit addresses 0x02, protocol mangling 0x04, SMBus PEC 0x08, no-start 0x10, target mode 0x20.

Semantics of a multi-message transfer [V D26]: messages may be reads and writes in any mix; there is **no STOP between them** (repeated START), which is exactly the "write register number, then read data" pattern. Message length is below 64 KiB because `len` is 16 bits.

Adapter object `struct i2c_adapter` [V H8]: `owner`, `class`, `algo`, `algo_data`, lock operations and a bus lock, `timeout`, `retries`, `dev`, `nr` (bus number), `name[48]`, `bus_recovery_info`, `quirks`.

Controller limitations are declared, not hidden: `struct i2c_adapter_quirks` has `flags`, `max_num_msgs`, `max_write_len`, `max_read_len`, `max_comb_1st_msg_len`, `max_comb_2nd_msg_len` [V D25]; flag bits [V H8]: combined-only 0, write-first 1, read-second 2, same-address 3, no clock stretching 4, no zero-length read 5, no zero-length write 6, no repeated START 7.

Timing parameters a controller driver takes from the board description (`struct i2c_timings`) [V D25]: bus frequency in Hz, SCL rise and fall time, SDA fall and hold time, internal SCL delay, digital filter width, analogue filter cut-off.

Bus recovery (`struct i2c_bus_recovery_info`) [V D25]: a `recover_bus` routine plus callbacks to read and drive SCL / SDA, so that a generic routine can clock a stuck target free.

**Consumer side** [V D25], [V D26]: a client driver is a `struct i2c_driver` (`probe(client)`, `remove`, `shutdown`, `alert`, `command`, `driver`, `id_table`, `detect`, `address_list`, `flags`) bound to `struct i2c_client` objects (`flags`, `addr`, `name[20]`, `adapter`, `dev`, `irq`, target callback). Because I2C devices cannot be discovered reliably, they are declared in tables (`struct i2c_board_info`: type name, flags, address, platform data, IRQ) or in the device tree. Transfer functions: `i2c_transfer(adap, msgs, num)`, `i2c_master_send(client, buf, count)`, `i2c_master_recv(client, buf, count)`, and the SMBus helpers (`i2c_smbus_read_byte_data(client, command)`, `..._write_byte_data`, `..._read_word_data`, `..._read_i2c_block_data`, ...).

Fault codes with a defined meaning (returned negative) [V D27]: `ENXIO` the address was not acknowledged (usually nothing there); `EAGAIN` arbitration lost; `ETIMEDOUT` the operation took too long (clock stretched too far, for example); `EOPNOTSUPP` the adapter cannot do this kind of message; `EPROTO` the target violated the protocol; `EBUSY` bus busy for too long; `ESHUTDOWN` adapter already suspended; `EBADMSG` bad packet error code; `EAFNOSUPPORT` 10-bit address not supported; `ENODEV` (from a probe) something answers but it is not the expected chip; `EINVAL` bad parameter detected before any I/O; `EIO` anything else.

**Target (slave) interface** [V D24], [V H8]

Structure: the controller driver gains target support (`reg_target` / `unreg_target`: program the own address, enable the target interrupts). A hardware-independent **backend** (for example an EEPROM emulation) registers a callback with `i2c_slave_register(client, callback)`. The controller driver reports what happens on the bus with `i2c_slave_event(client, event, &value)`; `value` is one byte and travels in both directions.

| Event | Enum value | Raised when | `value` | Return value of the backend |
|---|---|---|---|---|
| `I2C_SLAVE_READ_REQUESTED` | 0 | own address + read bit detected | backend supplies the first byte to send | always 0 |
| `I2C_SLAVE_WRITE_REQUESTED` | 1 | own address + write bit detected; no data yet | unused | 0 = ready; an error makes the bus driver refuse the following bytes until STOP |
| `I2C_SLAVE_READ_PROCESSED` | 2 | the previous byte has been shifted out and the next one is needed | backend supplies the next byte | always 0 |
| `I2C_SLAVE_WRITE_RECEIVED` | 3 | a byte arrived | the received byte | 0 = acknowledge it, error = do not acknowledge |
| `I2C_SLAVE_STOP` | 4 | STOP seen (can happen at any time) | unused | always 0; backend resets its state machine |

All five are mandatory for bus drivers and backends [V D24]. Details that are easy to get wrong [V D24]:

- "READ_PROCESSED" does **not** mean the remote controller acknowledged the previous byte. Hardware usually asks for the next byte while the previous one is still on the wire, so the last byte fetched may never be sent and must be offered again next time.
- The address phase is always acknowledged; the interface has no way to refuse it.
- There is no event that tells the backend whether the remote controller acknowledged a byte.
- The interface is byte by byte on purpose: buffers were considered and left out because a STOP can come at any time and register-like backends must act on each byte.
- Most controllers can be controller and target on the same bus at the same time; adding target support should not disable controller mode.
- The device must stay powered while it is registered as a target, since it has to recognise its address.

User-space view [V D28]: `/dev/i2c-N`; an ioctl selects the target address, plain `read` / `write` do one message, another ioctl does a combined transfer.

**kw-rtos: keep / drop** [D]

| Keep | Drop |
|---|---|
| `xfer(dev, msgs, num)` with a message of {address, flags, length, buffer}; the read flag with the Linux value 0x0001 | SMBus emulation layer, PEC, 10-bit addresses, protocol mangling flags |
| bus speed setting, a per-transfer timeout, one bus lock | adapter/algorithm split (one table is enough), bus numbering, class-based detection |
| optional bus recovery (clock out 9 pulses) | client driver objects and ID tables: a client is a const {bus device, address} pair |
| target mode exactly as the five events above, with a callback registered on the controller device | buffers in target mode, sysfs instantiation |
| a small set of fault codes: no acknowledge, arbitration lost, timeout, I/O error | the atomic transfer variant (unless a PMIC must be switched off with interrupts disabled) |

#### 2.4.5 SPI, SPI memories and SPI NOR

**Two kinds of driver** [V D29]: *controller drivers* touch the SPI hardware; *protocol drivers* talk to one chip through a controller. `struct spi_device` is the handle between them. Requests are queued per controller, executed in FIFO order per device, and complete through a callback; synchronous wrappers exist.

`struct spi_device` [V D30]: `controller`, `max_speed_hz`, `bits_per_word`, `mode`, `irq`, `controller_state`, `controller_data`, `modalias[32]`, chip-select number(s) and chip-select GPIO(s), delays (`word_delay`, `cs_setup`, `cs_hold`, `cs_inactive`).

Mode bits [V H9]:

| Bit | Name | Bit | Name |
|---|---|---|---|
| 0 | CPHA (clock phase) | 8 / 9 | transmit on 2 / 4 lines |
| 1 | CPOL (clock polarity); modes 0..3 = CPOL,CPHA | 10 / 11 | receive on 2 / 4 lines |
| 2 | chip select active high | 12 | toggle chip select after each word |
| 3 | LSB first | 13 / 14 | transmit / receive on 8 lines |
| 4 | 3-wire (shared data line) | 15 | 3-wire high-impedance turnaround |
| 5 | loopback | 16 | flip CPHA on receive-only transfers |
| 6 | no chip select | 17 / 18 | MOSI idles low / high |
| 7 | "ready" line (target can pause) | | |

`struct spi_transfer` (one segment) [V D30]: `tx_buf`, `rx_buf`, `len`, `speed_hz`, `bits_per_word`, `cs_change`, `cs_off`, `tx_nbits` / `rx_nbits` (single 1, dual 2, quad 4, octal 8), `delay`, `cs_change_delay`, `word_delay`, `error`, list link, and DMA/timestamp fields. Rules [V D30]:

- A transfer always clocks as many bytes in as out. No transmit buffer: zeroes are sent. No receive buffer: input is discarded.
- Chip select is asserted before the first segment and stays asserted until after the last segment of the message, unless `cs_change` asks for a pulse between segments or for it to stay asserted after the last one.
- Data in memory is in CPU byte order per word; words that are not 8 / 16 / 32 bits are right-justified.

`struct spi_message` (one transaction) [V D30]: list of transfers, `spi`, `status`, `complete` callback and `context`, `frame_length`, `actual_length`. A message is atomic on the bus: nobody else uses the bus until it is finished.

**Provider: `struct spi_controller`** [V D29], [V D30]:

| Operation | Contract |
|---|---|
| `setup(spi)` | record mode, clock rate and word size for one device. May be called while transfers for *other* devices are running, so it must not disturb shared registers |
| `cleanup(spi)` | free per-device state |
| `set_cs(spi, enable)` | drive chip select; may be called from interrupt context |
| `prepare_transfer_hardware` / `unprepare_transfer_hardware` | queue became non-empty / empty: power the block up / let it idle |
| `prepare_message` / `unprepare_message` | per-message set-up such as DMA mapping |
| `transfer_one_message(ctlr, msg)` | do a whole message; call `spi_finalize_current_message()` when finished |
| `transfer_one(ctlr, spi, xfer)` | do one segment; returns 0 when finished, 1 when still in progress (then `spi_finalize_current_transfer()` is called later), negative on error. Ignored if `transfer_one_message` is also set |
| `can_dma`, `handle_err`, `max_transfer_size`, `max_message_size`, `set_cs_timing`, `target_abort` | options |
| `mem_ops`, `mem_caps` | optional native support for memory-style commands (below) |
| `transfer(spi, msg)` | old interface: enqueue only, must not sleep; deprecated |

Description members: `bus_num`, `num_chipselect`, `mode_bits`, `bits_per_word_mask`, `min_speed_hz`, `max_speed_hz`, `flags`, `target` [V D30].

User-space view [V D31]: `/dev/spidevB.C`; `read` and `write` are half-duplex with chip select released between calls; an ioctl runs a multi-segment full-duplex message without releasing chip select; other ioctls get and set mode, bit order, word size and speed.

**spi-mem: memory-style commands** [V H9]. A flash command is described by four phases instead of raw segments:

| Phase | Members |
|---|---|
| command | number of bytes, bus width, double-rate flag, opcode (16 bit, so two-byte opcodes fit) |
| address | number of bytes, bus width, double-rate flag, value (64 bit) |
| dummy | number of **bytes**, bus width, double-rate flag |
| data | bus width, double-rate flag, ECC and byte-swap flags, direction (none 0, in 1, out 2), number of bytes, in/out buffer |

plus an optional maximum frequency for this one operation. Controller side (`struct spi_controller_mem_ops`): `supports_op`, `adjust_op_size` (split a long read/write to what the controller can do in one go), `exec_op`, `get_name`, direct-mapping calls (`dirmap_create` / `destroy` / `read` / `write` for memory-mapped flash access) and `poll_status` (hardware polling of the status register). Controller capability flags: double rate, ECC, byte swap, per-operation frequency and others. Consumer functions: `spi_mem_supports_op`, `spi_mem_adjust_op_size`, `spi_mem_exec_op`, `spi_mem_dirmap_*`, `spi_mem_poll_status`. (The member and function names are [V H9]; the short explanations of `adjust_op_size`, the direct mapping and `poll_status` are [M].)

If the controller has a native `exec_op` it is used; if it reports "not supported", or has none, the core builds an ordinary message out of the phases (opcode, address and dummy bytes in one temporary buffer, then the data segment) [V H9 `spi-mem.c`]. So one flash driver works on both a plain SPI controller and a dedicated flash controller.

**SPI NOR framework** [V D32], [V H9]:

- Policy: most flashes describe themselves through JEDEC JESD216 SFDP tables; the generic driver binds to the compatible string `jedec,spi-nor` and needs no per-chip entry. Explicit entries exist only for what SFDP does not cover (for example block protection) or for chips with wrong tables (fix-up hooks) [V D32].
- State kept per flash (`struct spi_nor`): `addr_nbytes`, `read_opcode`, `read_dummy` (in clock cycles), `program_opcode`, `erase_opcode`, the three protocols (read, write, register access), pointer to the parsed parameters, a bounce buffer, a lock [V H9].
- Upward interface: an MTD device (`struct mtd_info`: `size`, `erasesize`, `writesize`, `_read`, `_write`, `_erase`, `_sync`, `_lock`, `_unlock`; erase request = address + length + failing address) [V H9].
- Dummy handling: number of dummy bytes = dummy clock cycles x bus width of the dummy phase / 8; for a fast-read mode the dummy cycles are the sum of "mode clocks" and "wait states" from SFDP [V H9 `core.c`].

Opcodes [V H9 `include/linux/mtd/spi-nor.h`]:

| Opcode | Function | Opcode | Function |
|---|---|---|---|
| 0x06 / 0x04 | write enable / disable | 0x9F | read JEDEC ID |
| 0x05 / 0x01 | read / write status register 1 | 0x5A | read SFDP |
| 0x35 | read configuration register | 0x66, 0x99 | reset enable, reset |
| 0x03 | read | 0xB7 / 0xE9 | enter / exit 4-byte address mode |
| 0x0B | fast read | 0x13, 0x0C | read, fast read with 4-byte address |
| 0x3B / 0xBB | read 1-1-2 / 1-2-2 | 0x12 | page program with 4-byte address |
| 0x6B / 0xEB | read 1-1-4 / 1-4-4 | 0x21, 0x5C, 0xDC | erase 4 KiB, 32 KiB, sector with 4-byte address |
| 0x02 | page program (up to 256 bytes) | 0x32 / 0x38 | quad page program 1-1-4 / 1-4-4 |
| 0x20 | erase 4 KiB | 0xC7 | chip erase |
| 0x52 | erase 32 KiB | 0xD8 | sector erase (usually 64 KiB) |

Status register 1 bits [V H9]: bit 0 write in progress, bit 1 write enable latch, bits 2..4 block protect 0..2, bit 5 block protect 3 or top/bottom (chip dependent), bit 7 status register write protect.

SFDP as Linux reads it [V H9 `sfdp.c`, `sfdp.h`]:

| Item | Fact |
|---|---|
| read command | opcode 0x5A, always 3 address bytes and 8 dummy clock cycles, whatever the chip's normal addressing mode is |
| signature | 0x50444653 (the letters S, F, D, P read as a little-endian word) |
| header (8 bytes) | signature (4), minor revision (1), major revision (1), number of parameter headers minus one (1), unused (1) |
| parameter header (8 bytes) | ID low byte, minor, major, table length in 32-bit words, 3-byte table address, ID high byte |
| table IDs | basic flash parameter table 0xFF00; sector map 0xFF81; 4-byte address instruction table 0xFF84; xSPI profile 1.0 0xFF05; status/control register map 0xFF87 (multi-chip 0xFF88) |
| revisions | major 1; minor 0 (JESD216), 5 (A), 6 (B), 7 (C), 10 (F) |
| basic table length | 9 words in JESD216, 16 in JESD216B; the parser accepts up to 20 |
| basic table word 1 | bit 16: 1-1-2 fast read; bits 18:17 address bytes (0 = 3 only, 1 = 3 or 4, 2 = 4 only); bit 19 double rate; bit 20: 1-2-2; bit 21: 1-4-4; bit 22: 1-1-4 |
| basic table word 2 | density: if bit 31 is clear the size in bits is value + 1; if set, the size in bits is 2 to the power of (value without bit 31) |
| basic table words 8, 9 | four erase types, one per 16-bit half: low byte N gives the size 2^N bytes (0 = type not present), high byte is the opcode |
| fast-read descriptors | 16-bit halves: bits 4:0 wait states (dummy clocks), bits 7:5 mode clocks, bits 15:8 opcode |
| basic table word 11 | bits 7:4 = N, page size is 2^N bytes |
| basic table word 15 | bits 22:20 "quad enable requirement" (which status bit turns on quad mode; seven encodings) |
| limit | the parser refuses SFDP data larger than 16 KiB |

These are the Linux parser's view; the JEDEC document itself was not fetched in this session (another research topic should own JESD216).

**kw-rtos: keep / drop** [D]

| Keep | Drop |
|---|---|
| controller ops: `setup` (mode, speed, word size, chip select) and one synchronous "message" call taking an array of {tx, rx, length} segments with chip select held across them | message queue, asynchronous completion, `prepare_*` hooks, per-word sizes other than 8 bit, delays per segment, target mode |
| a compact memory operation {opcode, address + length, dummy bytes, data buffer + length + direction, line widths} and an optional native `mem_exec` in the controller ops, with the software fall-back to segments | direct mapping, hardware status polling, double rate, ECC, octal unless the hardware needs them |
| SPI NOR as its own small subsystem: SFDP header + basic table (density, address bytes, erase types, page size) with a tiny fall-back table for parts without SFDP; read, page program, erase, status polling | per-manufacturer tables, locking/OTP, sector maps for non-uniform parts, fix-up hooks |
| upward: the existing `kw_blockdev_t`-style read / program / erase / sync interface [R] (this is what MTD is in Linux) | MTD partition parsers |

#### 2.4.6 Serial core

Layers: the tty layer and line discipline on top, **serial core** in the middle, the hardware driver at the bottom. The hardware driver supplies port data (`struct uart_port`) and a method table (`struct uart_ops`), handles its interrupts and provides console output; serial core implements everything a terminal device needs once [V D33].

**`struct uart_ops`** [V D33]:

| Operation | Called with | Contract |
|---|---|---|
| `tx_empty(port)` | no lock; must not sleep | report whether transmit FIFO **and** shifter are empty |
| `set_mctrl(port, mctrl)` | port lock, interrupts off | drive RTS, DTR, OUT1, OUT2, loopback |
| `get_mctrl(port)` | port lock, interrupts off | report carrier detect, CTS, DSR, ring; report lines that do not exist as active (ring as inactive) |
| `stop_tx(port)` | port lock, interrupts off | stop transmitting as soon as possible (flow control) |
| `start_tx(port)` | port lock, interrupts off | start transmitting what is in the transmit buffer |
| `throttle` / `unthrottle` | | upper layer's buffers nearly full / free again (hardware flow control) |
| `send_xchar(port, ch)` | | send a high-priority character (XON/XOFF) |
| `stop_rx` / `start_rx` | port lock, interrupts off | stop / start receiving |
| `enable_ms(port)` | port lock, interrupts off | enable modem-status interrupts |
| `break_ctl(port, ctl)` | port mutex | start / stop sending a break |
| `startup(port)` | port mutex | claim the interrupt, initialise, enable reception. **Called only at the first open.** Must not raise RTS / DTR |
| `shutdown(port)` | port mutex | disable the port, release the interrupt. **Called only when the last user closes** |
| `flush_buffer(port)` | port lock, interrupts off | discard pending output, stop DMA |
| `set_termios(port, new, old)` | port mutex; must not sleep | word length, stop bits, parity, baud rate, flow control; also update the masks of receive errors to report or ignore |
| `set_ldisc` | | line discipline changed |
| `pm(port, state, oldstate)` | | power the port on (state 0) or off (state 3); called at first open and last close, except for the console |
| `type`, `request_port`, `release_port`, `config_port`, `verify_port` | | identification and resource handling for auto-configured ports |
| `ioctl(port, cmd, arg)` | | port-specific commands |
| `poll_init`, `poll_put_char`, `poll_get_char` | must not sleep | **polled** I/O for the kernel debugger: `poll_put_char` waits for FIFO space; `poll_get_char` returns a "no character" value at once if nothing is there |

Modem-control bit values [V H10]: DTR 0x002, RTS 0x004, CTS 0x020, carrier 0x040, ring 0x080, DSR 0x100, OUT1 0x2000, OUT2 0x4000, loopback 0x8000.

`struct uart_port` [V H10]: `lock`, register location (`iobase` / `membase` / `mapbase`, `regshift`, `iotype`), `irq`, `uartclk`, `fifosize`, `x_char`, `read_status_mask`, `ignore_status_mask`, `icount` (counters: rx, tx, frame, overrun, parity, break, buffer overrun, and the four modem lines), `mctrl`, `type`, `ops`, `line` (port index), `dev`, `cons`, `flags`, RS-485 settings, `private_data`. It also carries optional per-port overrides of several operations.

`struct uart_driver` [V H10]: `owner`, `driver_name`, `dev_name`, `major`, `minor`, `nr` (number of ports), `cons`.

Registration and helpers [V D33], [V H10]: `uart_register_driver(drv)` once per driver, `uart_add_one_port(drv, port)` per port, `uart_remove_one_port`, `uart_suspend_port` / `uart_resume_port`. From the interrupt handler: `uart_insert_char(port, status, ...)` hands a received character up together with its error status; the transmit side takes characters from a FIFO owned by the upper layer (`uart_fifo_get`, `uart_xmit_advance`, or the `uart_port_tx()` helper) and calls `uart_write_wakeup(port)` when there is room again. Helpers: `uart_get_baud_rate`, `uart_get_divisor`, `uart_update_timeout`, `uart_console_write` (adds a carriage return before each line feed), `uart_parse_options` / `uart_set_options` for console set-up.

Locking model [V D33]: a per-port spinlock protects the modem state, the counters and the transmit buffer indices; a per-port mutex serialises open, close and reconfiguration.

**kw-rtos: keep / drop** [D]

| Keep | Drop |
|---|---|
| the split: a UART class core with the ring buffers, blocking read/write and the file operations, above a small hardware table | tty layer, line disciplines, termios, job control |
| hardware ops: configure (baud, data bits, parity, stop bits, flow control), `startup` at first open, `shutdown` at last close, `start_tx`, `stop_tx`, `tx_empty` | modem lines other than RTS/CTS, break, XON/XOFF, throttle, port auto-configuration, RS-485, ISO 7816 |
| polled output and input as part of the same table (console before interrupts work, panic output, boot loaders) | the separate console object and its registration |
| receive error counters (overrun, framing, parity) | per-port operation overrides |

#### 2.4.7 SPMI

No prose document exists for SPMI in the rendered documentation (1.1); everything here is from the header and the core file [V H11].

| Object | Members |
|---|---|
| `struct spmi_controller` | `dev`, `nr` (bus number), `cmd(ctrl, opcode, sid)`, `read_cmd(ctrl, opcode, sid, addr, buf, len)`, `write_cmd(ctrl, opcode, sid, addr, buf, len)`, private area |
| `struct spmi_device` | `dev`, `ctrl`, `usid` (unique slave identifier) |
| `struct spmi_driver` | `driver`, `probe(sdev)`, `remove(sdev)`, `shutdown(sdev)` |

Slave identifiers: at most 16 per bus (`SPMI_MAX_SLAVE_ID` = 16, i.e. 0..15) [V H11]. In the device tree a device is `<id type>` with type 0 = unique ID and 1 = group ID [V H11].

Command opcodes passed to the controller [V H11 `include/linux/spmi.h`]:

| Opcode | Command | Opcode | Command |
|---|---|---|---|
| 0x00 | extended write | 0x1A | transfer bus ownership |
| 0x10 | reset | 0x1B | "DDB master read" (DDB = device descriptor block: [M]) |
| 0x11 | sleep | 0x1C | "DDB slave read" |
| 0x12 | shutdown | 0x20 | extended read |
| 0x13 | wakeup | 0x30 | extended write long |
| 0x14 | authenticate | 0x38 | extended read long |
| 0x15 | master read | 0x40 | write |
| 0x16 | master write | 0x60 | read |
| | | 0x80 | zero write |

Register access functions and their limits [V H11 `drivers/spmi/spmi.c`]:

| Function | Opcode | Address width | Length |
|---|---|---|---|
| `spmi_register_read` / `spmi_register_write` | 0x60 / 0x40 | 5 bits (0..0x1F) | exactly 1 byte |
| `spmi_register_zero_write` | 0x80 | register 0 | 7 data bits |
| `spmi_ext_register_read` / `_write` | 0x20 / 0x00 | 8 bits | 1..16 bytes |
| `spmi_ext_register_readl` / `_writel` | 0x38 / 0x30 | 16 bits | 1..8 bytes |
| `spmi_command_reset` / `_sleep` / `_wakeup` / `_shutdown` | 0x10 / 0x11 / 0x13 / 0x12 | - | - |

The core passes the base opcode and the length separately; how the byte count or address is merged into the command frame on the wire is the controller driver's business. The spacing of the base values (0x00..0x0F for 16 lengths, 0x20..0x2F, 0x30..0x37 and 0x38..0x3F for 8 lengths, 0x40..0x5F and 0x60..0x7F for 32 addresses, 0x80..0xFF for 7 data bits) suggests that the low bits carry (length - 1), the 5-bit address or the 7 data bits: this is an inference, the MIPI SPMI specification is not public and was not read [M].

Power management convention [V H11]: a slave driver that uses runtime PM gets a SLEEP command sent on runtime suspend and a WAKEUP command on runtime resume. Register maps over SPMI exist in two flavours [V H14 `regmap-spmi.c`]: "base" takes one-byte register numbers and uses the single-byte register read / write commands (with the zero-write command for register 0); "extended" takes two-byte register numbers and uses the extended commands, splitting a transfer into pieces of at most 16 bytes for registers up to 0xFF and switching to the "long" commands above that.

**kw-rtos: keep / drop** [D]: keep the three controller operations exactly as they are (they are already minimal), the opcode table, the range checks, and one read and one write helper that pick the command from address and length. Drop the device/driver objects for slaves (a PMIC is a const {bus, slave id} pair), bus ownership transfer, authentication, descriptor block reads unless a use appears.

#### 2.4.8 Watchdog

`struct watchdog_device` [V D34]: `id`, `parent`, `info` (identity string and option flags), `ops`, `bootstatus`, `timeout`, `pretimeout`, `min_timeout`, `max_timeout` (all in **seconds**), `min_hw_heartbeat_ms`, `max_hw_heartbeat_ms`, `status` bits, `driver_data`, notifier blocks, governor.

**`struct watchdog_ops`** [V D34]:

| Operation | Mandatory | Contract |
|---|---|---|
| `start(wdd)` | yes | start counting |
| `stop(wdd)` | no | stop; hardware that cannot be stopped simply has none. Then the core marks the hardware as running and keeps pinging it itself after the last close, and the driver must declare `max_hw_heartbeat_ms` |
| `ping(wdd)` | no | restart the countdown; if absent the core calls `start` instead |
| `status(wdd)` | no | status flags |
| `set_timeout(wdd, seconds)` | no | change the timeout; must store the value really achieved; "invalid argument" when out of range, "I/O error" when the write failed |
| `set_pretimeout(wdd, seconds)` | no | early warning (interrupt) that many seconds *before* the reset; 0 disables |
| `get_timeleft(wdd)` | no | seconds until reset |
| `restart(wdd)` | no | use the watchdog to reset the machine |
| `ioctl` | no | driver-specific commands, tried before the generic ones |

Behaviour implemented once by the core [V D34], [V D35]:

- Opening the device starts the watchdog; any write is a ping; closing stops it, unless "no way out" is set or the "magic close" option is on and the character `V` was not the last thing written.
- If the wanted timeout is longer than the hardware can count (`max_hw_heartbeat_ms`), the core pings the hardware itself on behalf of the user and stops doing so when the user's own deadline passes.
- `min_hw_heartbeat_ms`: hardware that must not be pinged more often than this.
- Status bits: active (user is expected to ping), no-way-out, hardware-running (the hardware counts although nobody has the device open, e.g. started by the boot loader; opening then pings instead of starting).
- Helpers: stop on reboot, stop on unregister, initial timeout from a parameter or from the device tree, restart-handler priority (0 last resort, 128 default, 255 highest), pretimeout notification (callable from interrupt context).

ioctl interface [V H12]: group letter `W`; command numbers 0 get support info, 1 get status, 2 get boot status, 3 get temperature, 4 set options, 5 keep alive, 6 set timeout, 7 get timeout, 8 set pretimeout, 9 get pretimeout, 10 get time left. Option flags: set-timeout supported 0x0080, magic close 0x0100, pretimeout 0x0200, keep-alive ping 0x8000, "last reset was caused by the watchdog" 0x0020 (others: overheat 0x0001, fan 0x0002, external 0x0004 / 0x0008, power under 0x0010, power over 0x0040, alarm only 0x0400). Set-options values: disable 0x0001, enable 0x0002.

**kw-rtos: keep / drop** [D]: keep `start`, `stop` (may be absent), `ping`, `set_timeout`, `get_timeleft`, with the timeout in **milliseconds** (seconds are too coarse for an MCU); keep "open starts, write pings" for the file operations and a boot-status flag "reset by watchdog". Drop pretimeout governors, the software ping worker (unless the hardware maximum is too short), magic close, restart handlers, sysfs.

#### 2.4.9 Timekeeping

| Concept | Object and members | Contract | Source |
|---|---|---|---|
| clock source | `struct clocksource`: `read(cs)` returning a 64-bit cycle count, `mask` (valid bits), `mult`, `shift`, `rating`, `flags`, `enable` / `disable`, `suspend` / `resume`, `max_idle_ns`, `name` | a free-running, monotonic counter that never stops while the system runs (it may stop in suspend) and reads consistently even if the hardware delivers it in two halves. Nanoseconds are approximately (cycles x mult) >> shift; the registration helper computes `mult` and `shift` from the frequency. A 32-bit counter at 100 MHz wraps after about 43 s, so the core handles wrapping with `mask` | [V D36], [V H13] |
| clock event device | `struct clock_event_device`: `event_handler` (installed by the core, called from the timer interrupt), `set_next_event(delta, dev)`, `set_next_ktime`, `set_state_periodic` / `_oneshot` / `_oneshot_stopped` / `_shutdown`, `tick_resume`, `suspend` / `resume`, `features`, `mult`, `shift`, `min_delta_ns`, `max_delta_ns`, `min_delta_ticks`, `max_delta_ticks`, `rating`, `irq`, `cpumask` | the reverse of a clock source: program an interrupt a given number of ticks ahead. Customarily one per CPU core on SMP. No wrap mask needed because the core never programs beyond the device's range | [V D36], [V H13] |
| event device states | detached, shutdown, periodic, one-shot, one-shot stopped | | [V H13] |
| event device features (`CLOCK_EVT_FEAT_...`) | `PERIODIC` 0x01, `ONESHOT` 0x02, `CLOCKSOURCE_COUPLED` 0x04, `C3STOP` 0x08 (stops in deep idle states: [M]), `DUMMY` 0x10, `DYNIRQ` 0x20, `PERCPU` 0x40, `HRTIMER` 0x80 | | [V H13] |
| scheduler clock | `sched_clock()` | nanoseconds since boot; must be fast, monotonic, callable from any context; may stop during suspend; wraps only at 64 bits; falls back to the tick counter | [V D36] |
| delay timer | a registered counter read used for short delays | replaces calibrated busy loops, which are wrong when the CPU frequency changes | [V D36] |

kw-rtos already has this split in its board interface: a 64-bit free-running cycle counter (`kw_board_clock_cycles`) and an alarm at an absolute cycle count (`kw_board_alarm_set`) for the tickless mode [R]. That is a clock source plus a one-shot clock event device.

**kw-rtos: keep / drop** [D]: keep the two functions as direct calls of the architecture/SoC layer (they run on every tick and idle entry and must work before any driver is initialised; an operations table buys nothing). Offer additional hardware timers to applications through a small counter class (start, stop, read, set alarm). Drop ratings, selection among several sources, `mult`/`shift` conversion in favour of a build-time frequency constant, broadcast devices.

#### 2.4.10 regmap

Purpose: one register-access API for devices behind any bus (memory mapped, I2C, SPI, SPMI), with optional caching, range checking, locking and byte-order handling, so that a driver for a PMIC or codec does not care how its registers are reached. No rendered prose document was found (1.1); facts are from the header [V H14].

`struct regmap_config` [V H14] (member names are verified; the short explanations in parentheses are [M]):

| Group | Members |
|---|---|
| geometry | `reg_bits`, `val_bits`, `pad_bits`, `reg_stride`, `reg_shift`, `reg_base`, `max_register` |
| access rules | callbacks `writeable_reg`, `readable_reg`, `volatile_reg` (never cache), `precious_reg` (reading has side effects), "no-increment" variants; or the same as tables (`wr_table`, `rd_table`, `volatile_table`, ...) |
| custom access | `reg_read`, `reg_write`, `reg_update_bits`, bulk `read` / `write`, `max_raw_read`, `max_raw_write` |
| locking | `can_sleep`, `fast_io` (use a spinlock), `disable_locking`, custom `lock` / `unlock`, hardware spinlock options |
| cache | `cache_type` (enumerators `REGCACHE_NONE`, `_RBTREE`, `_FLAT`, `_MAPLE`, `_FLAT_S`), `reg_defaults` (power-on values), raw defaults |
| wire format | `read_flag_mask`, `write_flag_mask` (bits ORed into the register number for the direction), `use_single_read`, `use_single_write`, `can_multi_write`, register and value byte order |
| indirect access | `ranges` (paged registers) |

`struct regmap_bus` (what a bus back-end provides) [V H14]: `write`, `gather_write`, `async_write`, `reg_write`, `reg_update_bits`, `read`, `reg_read`, no-increment variants, `fast_io`, default byte orders, `max_raw_read` / `max_raw_write`.

Consumer API [V H14]: `regmap_read`, `regmap_write`, `regmap_update_bits` (a read / modify / write cycle on the masked bits; the underlying function can report whether a write was actually done and has a "force" option, so an unchanged value need not be written [V H14 `regmap.c`]), `regmap_set_bits`, `regmap_clear_bits`, `regmap_test_bits`, `regmap_write_bits`, `regmap_bulk_read` / `_write`, `regmap_raw_read` / `_write`, `regmap_noinc_read` / `_write` (FIFO register), `regmap_multi_reg_write` (sequence of {register, value, delay}), `regmap_register_patch`, bit-field handles (`regmap_field_read` / `_write` with {register, lsb, msb}), `regmap_read_poll_timeout`, cache control (`regcache_sync`, `regcache_cache_only`, `regcache_cache_bypass`, `regcache_mark_dirty`). Constructors exist for memory-mapped I/O, I2C, SPI and both SPMI flavours.

**kw-rtos: keep / drop** [D]: for memory-mapped IP use plain accessors and bit macros (next section), not regmap. For slow-bus devices keep a tiny map object {read function, write function, bus device, address} with read, write, update-bits and bulk access. Drop caches, access tables, paging, byte-order options, asynchronous writes.

#### 2.4.11 Memory-mapped I/O and bit-field helpers

Accessor families [V D37]:

| Family | Properties |
|---|---|
| `readb` / `readw` / `readl` / `readq`, `writeb` / ... (8, 16, 32, 64 bit) | the default. Ordered against each other and against DMA; fixed little-endian view of the device |
| `..._relaxed` | ordered only against other register accesses; cheaper on architectures where the full barrier is expensive; for hot paths, with a comment |
| `__raw_...` | no barrier, no byte swapping; not for registers in portable code |
| `ioread32` / `iowrite32` (+ `be` variants) | same as the default family but also usable on port I/O mappings; big-endian variants for big-endian devices |
| `readsl` / `writesl` etc. | repeated access to **one** address (a FIFO register) from/to a memory buffer, without byte swapping |
| `memcpy_fromio` / `memcpy_toio` / `memset_io` | blocks of device memory; ordinary `memcpy` must not be used on device memory |

Rules [V D37]: a register address is an opaque token, not a pointer to dereference; accesses must be aligned to their size; a default mapping guarantees no caching, no speculative access, no reordering, no merging and no repetition of accesses; on buses that post writes, read a register back when the effect must have happened before continuing.

Bit helpers [V H15]: `BIT(n)`, `BIT_ULL(n)`, `GENMASK(high, low)`, `GENMASK_ULL`, sized variants (`BIT_U8` .. `BIT_U64`, `GENMASK_U8` .. `GENMASK_U64`); `FIELD_GET(mask, value)` (extract and shift down), `FIELD_PREP(mask, value)` (shift up and mask), `FIELD_PREP_CONST`, `FIELD_FIT` (does the value fit), `FIELD_MAX`, `FIELD_GET_SIGNED`, `FIELD_MODIFY(mask, pointer, value)`; lower-case `field_get` / `field_prep` for masks that are not compile-time constants. The mask alone describes a field; the shift is derived from it by the compiler, so there is no separate shift constant to keep in sync.

Polling helpers [V H15]: `readl_poll_timeout(address, variable, condition, delay_us, timeout_us)` and `_atomic` variants that busy-wait; a generic `read_poll_timeout(operation, ...)`; `poll_timeout_us`.

**kw-rtos: keep / drop** [D]: keep all of the idea, it costs no code: inline 8/16/32-bit accessors on `volatile` pointers, mask-only field macros, one out-of-line "wait until (register & mask) == value or timeout" function, one "update masked bits" function, FIFO read/write loops. Drop the mapping step, port I/O, relaxed/raw families (on Cortex-M and small RISC-V a plain volatile access is already what is wanted; add an explicit barrier only where a write must take effect before the next instruction, [M]).

### 2.5 Patterns common to all subsystems

1. **Three roles.** A *provider* fills a const table of operations and a small description (limits, capabilities). A *core* implements the consumer API once: argument checks, locking, queueing, reference counts, emulation of what a provider lacks. A *consumer* holds an opaque handle. [V D19], [V D21], [V D29], [V D33], [V D34]
2. **Capabilities are declared.** I2C functionality bits and quirks, SPI mode bits, DMA capability mask and widths, MMC caps: the core refuses or emulates instead of each driver failing in its own way. [V D25], [V D30], [V D21], [V H7]
3. **Calling context is part of the contract.** Every operation is documented as "may sleep" or "atomic"; clocks even split one action in two for that reason. [V D19], [V D21], [V D33]
4. **Asynchronous at the bottom, synchronous wrappers above.** DMA, SPI and MMC providers start work and report completion later; blocking calls are built in the core. [V D20], [V D29], [V H7]
5. **First open / last close** drive hardware bring-up and power-down for stream devices (`startup` / `shutdown`). [V D33]
6. **Devices that cannot be discovered are described as data** (board tables, device tree), never probed by poking addresses. [V D6], [V D25]
7. **Errors are small negative integers with agreed meanings per subsystem.** [V D27], [V H7]
8. **File operations belong to the class core**, hardware drivers only fill the class table (2.2.5).

## 3. Recommendations for kw-rtos

Everything in this section is [D] unless tagged otherwise. Sizes tagged [P] were measured on scratch prototypes (not in the repository) built with arm-none-eabi-gcc 13.3.1, `-Os -mthumb -ffunction-sections -fdata-sections`, for `-mcpu=cortex-m0` and `-mcpu=cortex-m3`; structure sizes are for 32-bit pointers.

Relation to the orchestrator's design frame (`design/FRAME.md` [R]): the frame already decides the outline of the driver model (its section 3) and lists as out of scope the generic bus core with run-time enumeration, sysfs, deferred probe, devres and hot-plug. This section is written to fit inside that frame: 3.1 gives the Linux-side reasons for those decisions, 3.2 and 3.4 propose the contents of the structures the frame names, and the one place where 3.2 departs from the frame's wording is marked with its cost.

Context numbers from the repository's existing build outputs [R]: `build/arm/smp_demo.elf` text 7,908 bytes (kernel + demo, Cortex-M3); `build/mod/modhost.elf` text 46,428 bytes (kernel + shell + file system + module loader), of which littlefs alone is about 16 KB (`lfs_arm_1.o` text 15,968). The driver layer has to be judged against these.

### 3.1 What to take from Linux and what to leave

| Linux mechanism | Decision | Reason |
|---|---|---|
| driver object separate from device object; one driver, many instances | **keep** | it is the model the user asked for and costs one pointer per device |
| state container, embedding, `container_of` | **keep** | no globals, multi-instance for free |
| const operation tables per class + class core + opaque consumer calls | **keep** | this is where the code sharing comes from |
| `file_operations` implemented by the class core | **keep** | of the six mandatory entry points, five (open, close, read, write, ioctl) are then written once per class; only `init` is written per driver |
| probe once per device, with "not my device" distinguished from "failed" | **keep** | needed for loadable drivers and for boards with optional parts |
| devices described as data, never discovered | **keep** | the only option for on-chip IP anyway |
| suspend children first / resume parents first, order = registration order | **keep**, as "reverse table order / table order" | one loop each |
| first open / last close powering a stream device | **keep** | simple and saves power without a runtime-PM framework |
| capability / limit declaration by small flag words | **keep, small** | lets a class core refuse what a controller cannot do |
| `bus_type` objects, bus registration, run-time matching for built-in drivers | **drop** | all on-chip devices are "platform" devices; binding is known at build time |
| `of_device_id` string tables, device tree blob and parser on the chip | **drop** | 196 bytes per entry [V H3]; the frame's build-time generated const tables and a 32-bit hash of the compatible string replace them |
| sysfs, kobject, uevent, classes as objects, attribute groups | **drop** | serves a user space that does not exist here |
| hot-plug, device reference counting, `release` callbacks | **drop** | nothing is ever unplugged; only a loadable driver can go away |
| deferred probe | **drop** | replaced by a dependency-sorted device table |
| devres | **drop** | no dynamic allocation, no detach of built-in drivers; 16 bytes per resource [V D7] |
| initcall levels (early, 0 to 7, and their variants) | **reduce to 2 phases** | before and after the scheduler starts |
| `dev_pm_ops` with 23 callbacks | **reduce to 2** (`suspend`, `resume`) | hibernation does not exist; the "noirq" work belongs to the architecture layer |
| runtime PM framework | **reduce** to an optional use counter per device | more than 50 helpers and a work queue in Linux [V D18] |
| module owner counting on every call | **replace** by "cannot unload while any of its devices is open" | one counter that already exists |
| character device numbers, `cdev`, misc devices | **replace** by lookup by name in the generated `/dev` name table | |
| asynchronous probing, driver override, device links, `sync_state` | **drop** | |
| `poll` / `select` | **leave out at first**; reserve room | see open question 5 |

### 3.2 Proposed minimal structure layout

The orchestrator's design frame (`design/FRAME.md`, section 3, read at the end of this session [R]) already fixes the outline: a const `struct kw_driver` with init/exit once per driver, probe/remove once per device, the file operations, suspend/resume and a pointer to class operations; a `struct kw_device` whose const part holds driver, config and a pointer to a small mutable part; build-time binding for built-in drivers; run-time binding only for driver modules, by a 32-bit hash of the compatible string; a separate small name table for `/dev` nodes. The layout in 3.2.1 fills that outline in and was prototyped (Appendix A). It differs from the frame's wording in exactly one place (where the driver-data pointer lives), explained in remark 1. A second layout that deviates more was prototyped as well; 3.2.3 gives its cost, as the frame asks for any deviation.

#### 3.2.1 Frame-aligned layout (recommended)

```c
/* ---- proposal; sizes for 32-bit targets [P] ---- */

struct kw_device;                         /* one device instance  */
struct kw_file;                           /* one open             */

/* One per driver, const. Every callback has its Linux meaning. */
struct kw_driver {                        /* 52 bytes */
    int  (*init)(void);                             /* once per driver; mandatory (may be the shared "nothing to do") */
    void (*exit)(void);                             /* once per driver; NULL for a driver that is never unloaded      */
    int  (*probe)(const struct kw_device *dev);     /* once per device: identify, bind, bring the hardware up; NULL ok */
    int  (*remove)(const struct kw_device *dev);    /* once per device; NULL ok                                        */
    int  (*open)(struct kw_file *f);                                    /* mandatory */
    int  (*close)(struct kw_file *f);                                   /* mandatory */
    int  (*read)(struct kw_file *f, void *buf, uint32_t len);           /* mandatory: bytes or negative error */
    int  (*write)(struct kw_file *f, const void *buf, uint32_t len);    /* mandatory: bytes or negative error */
    int  (*ioctl)(struct kw_file *f, uint32_t cmd, void *arg);          /* mandatory */
    int  (*suspend)(const struct kw_device *dev);   /* NULL ok */
    int  (*resume)(const struct kw_device *dev);    /* NULL ok */
    const void *class_ops;                          /* table of the driver's class (3.4); NULL if it has none */
    uint32_t compat;                                /* 32-bit hash of the compatible string (run-time binding) */
};

/* Mutable part of a device: RAM, zero-initialised (.bss, no load image). */
struct kw_devstate {                      /* 4 bytes */
    uint8_t flags;                        /* BOUND, READY, SUSPENDED, FAILED */
    uint8_t opens;                        /* open count                      */
    uint8_t users;                        /* optional power use count        */
    int8_t  err;                          /* why init/probe failed           */
};

/* One per device instance. Const (ROM) when the driver is bound at build time;
 * a RAM object only for a device that waits for a loadable driver. */
struct kw_device {                        /* 16 bytes */
    const struct kw_driver *drv;          /* NULL in a RAM object until a driver registers        */
    const void *cfg;                      /* const config generated from the board description    */
    void *data;                           /* the driver's per-device data ("driver data")         */
    struct kw_devstate *state;            /* the 4 mutable bytes above                            */
};

struct kw_devname { const char *name; const struct kw_device *dev; };   /* 8 bytes, only for /dev nodes        */
struct kw_unbound { uint32_t compat;  struct kw_device *dev; };         /* 8 bytes, only for devices that wait */

/* Common head of the const config of a memory-mapped device. */
struct kw_res {                           /* 8 bytes */
    uintptr_t base;                       /* register base              */
    uint16_t  irq;                        /* 0xFFFF: none               */
    uint8_t   clk;                        /* clock id, 0xFF: none       */
    uint8_t   rst;                        /* reset line id, 0xFF: none  */
};

/* One open of a device (the POSIX layer keeps these in its descriptor table). */
struct kw_file {                          /* 16 bytes of RAM per open */
    const struct kw_device *dev;
    uint32_t pos;                         /* for seekable devices (flash, eMMC) */
    void    *priv;                        /* free for the class core / driver   */
    uint16_t flags;                       /* open flags, e.g. non-blocking      */
    uint16_t refs;
};

/* generated tables */
extern const struct kw_driver *const kw_drivers[];   /* built-in drivers, for the per-driver init() */
extern const struct kw_device *const kw_devices[];   /* all devices in probe order (providers first) */
extern const struct kw_devname       kw_devnames[];
extern const struct kw_unbound       kw_unbound[];
```

How a driver and the generated board file use it (shape only):

```c
/* class core (written once): state every UART driver's data starts with */
struct kw_uart_port { /* lock, receive and transmit rings, current configuration ... */ int placeholder; };

/* driver */
struct xuart_cfg  { struct kw_res res; uint32_t fifo_depth; };              /* const */
struct xuart_data { struct kw_uart_port port; uint32_t irq_mask_shadow; };  /* RAM   */
const struct kw_driver xuart_driver = {
    kw_drv_init_none, NULL, xuart_probe, NULL,
    kw_uart_open, kw_uart_close, kw_uart_read, kw_uart_write, kw_uart_ioctl,   /* the UART class core's functions */
    xuart_suspend, xuart_resume, &xuart_uart_ops, 0x00000000u /* placeholder: the generator puts the hash here */ };

/* generated from the board description, node "uart0" */
static struct xuart_data      uart0_data;                 /* .bss */
static struct kw_devstate     uart0_state;                /* .bss */
static const struct xuart_cfg uart0_cfg = { { 0x40001000u, 12, 3, 0xFF }, 16 };   /* placeholder numbers */
const struct kw_device        dev_uart0 = { &xuart_driver, &uart0_cfg, &uart0_data, &uart0_state };
```

#### 3.2.2 Measured cost [P]

| Item | Cortex-M0 | Cortex-M3 |
|---|---|---|
| core with build-time binding only: per-driver init with failure marking, probe in table order, find by name, open, close, read, write, ioctl, suspend-all, resume-all, five stub functions | 508 bytes of code, 0 RAM | 494 bytes of code, 0 RAM |
| same plus run-time binding (`kw_driver_register` / `kw_driver_unregister`) | 750 bytes, 0 RAM in the core | 722 bytes, 0 RAM in the core |
| read / write / ioctl wrapper, with or without run-time binding | 12 bytes each | 8 bytes each |
| per driver | 52 bytes ROM + 4 bytes in `kw_drivers[]` + its class table | same |
| per device bound at build time | 16 bytes ROM + 4 bytes in `kw_devices[]` + 4 bytes RAM, plus its config and data; + 8 bytes ROM if it has a `/dev` name | same |
| per device that waits for a loadable driver | the 16-byte object is in RAM (and has a 16-byte load image) + 8 bytes ROM in `kw_unbound[]` | same |
| per open | 16 bytes RAM | same |

For orientation only (an assumed board, not a project fact): 14 drivers, 16 devices, 8 of them with a `/dev` name, 1 waiting for a loadable driver. Tables: about 1.2 KB of ROM (drivers 728, devices 240 + 16, pointer tables 120, names 64, ids 8) and 80 bytes of RAM, plus 0.5 KB of code (0.75 KB with run-time binding). The whole model is under 2 KB.

Remarks:

1. **Where the driver-data pointer lives (the one difference from the frame's wording).** The frame puts the driver-data pointer into the mutable part. For a built-in device the address of its data is known at build time, so the pointer can be const: 16 bytes ROM + 4 bytes of zero-initialised RAM per device. Keeping it in the mutable part costs 12 bytes ROM + 8 bytes RAM, and either an 8-byte load image for the initialised RAM object or code in every probe to set it, so the const placement saves 4 bytes of RAM and at least 4 bytes of image per device and costs nothing. A device that waits for a loadable driver is a RAM object as a whole, so the module's probe can still store its data pointer there. The core code is the same size for both placements (measured: 508 / 494 bytes).
2. **Devices that wait for a loadable driver are RAM objects.** Then `dev->drv` is valid for every bound device and no dispatch function or class core needs a "which driver?" lookup: the wrappers stay 12 / 8 bytes. (The alternative, const entries plus a RAM binding table consulted on every call, was measured in the other prototype: wrappers of 28 / 30 bytes plus a 40-byte helper.)
3. **No conditional members; layout changes are caught by the symbol hash.** These structures are part of the interface between firmware and separately built driver modules. The frame's export table hashes the symbol name together with an ABI tag: the tag of `kw_driver_register` (and of each class core's entry points) must change whenever `struct kw_driver`, `struct kw_device` or a class table changes, so that an old module is refused at load time instead of calling through a shifted table. Linux is deliberately not a model here (2.1.8).
4. **Mandatory slots are never NULL**, so the dispatch functions need no checks. The shared stubs cost 4 to 6 bytes each. Enforce this in the generator or with a host-side check, not at run time.
5. **Optional slots (`exit`, `probe`, `remove`, `suspend`, `resume`) may be NULL** and mean "nothing to do", as the frame says.
6. **The file operations of a class driver are the class core's functions** (the example above names `kw_uart_open` and so on). That is the Linux lesson of 2.2.5 inside the frame's flat structure: the pointers are per driver, the code is per class. A separate shared table per class would save 16 bytes per additional driver of the same class and cost 4 bytes for a class with a single driver; with one UART, one I2C, one SPI and one eMMC host per board it does not pay.
7. **Function-pointer tables defeat linker garbage collection**: every function named in a const table that is itself referenced is kept, whether it is ever called or not. Keep the class tables narrow; put rarely needed features behind a build option in the driver source and leave the slot NULL.
8. **Per-driver `init()` through a generated call list is cheaper than a table**: the generator knows from the binding file which drivers have a real `init`; it can emit direct calls for those only (a direct call costs about the same 4 bytes as a table entry, and the common "nothing to do" case then costs nothing). The prototype uses a pointer table and a loop, which is the upper bound.
9. If no board ever has a device waiting for a loadable driver, `kw_devices[]` can be an array of structures instead of pointers (4 bytes less per device).
10. A driver that serves several hardware variants uses a variant field in its config instead of a match table with data pointers.

#### 3.2.3 The variant that was also prototyped, and why it is not recommended

Variant "P": `init(dev)` per device and re-runnable (no per-driver init/exit in the structure), a pointer to a per-class file-operation table instead of five inline slots, and the mutable state embedded at the start of the driver's data (no separate state object).

| | Frame-aligned (3.2.1) | Variant P |
|---|---|---|
| `struct kw_driver` | 52 bytes | 36 bytes + 20 bytes per class |
| per device | 16 + 4 bytes ROM, 4 bytes RAM | 20 bytes ROM, 4 bytes RAM |
| core code, build-time binding (M0 / M3) | 508 / 494 bytes | 430 / 422 bytes |
| core code with run-time binding (M0 / M3) | 750 / 722 bytes, wrappers unchanged | 764 / 766 bytes + 32 bytes RAM, wrappers 28 / 30 bytes |
| assumed board above, tables | about 1.2 KB ROM, 80 bytes RAM | about 1.0 KB ROM, 96 bytes RAM |

The frame-aligned layout is larger by about 170 bytes of tables and, without run-time binding, about 75 bytes of code; with run-time binding the code is the same size and its dispatch is shorter. That is noise next to the first real driver. Variant P gives no size reason to leave the frame, it complicates run-time binding (a module's data cannot be embedded in a firmware-generated object), and it changes the Linux meaning of `init`. Two of its ideas survive inside the frame at no cost: the class core supplies the file operations (remark 6), and the hardware bring-up is a plain re-runnable function shared by `probe`, `resume` and the boot loaders (3.3, 3.7).

### 3.3 Life cycle and call order

| Callback | When | Cardinality | Linux counterpart |
|---|---|---|---|
| `init()` | boot, before any probe (built-in); inside `kw_driver_register()` (loadable: the module's own entry function [R] calls `kw_driver_register()`, which calls `init()`) | once per driver | the driver's `module_init` function |
| `exit()` | when a loadable driver is unregistered | once per driver | `module_exit` |
| `probe(dev)` | boot, in table order; for a loadable driver at registration, for each waiting device with the same compatible hash | once per device | `probe`: is the hardware there, is it a version I support, initialise data, connect the interrupt, look up providers, bring the hardware up |
| `open` / `close` | per open; the class core turns the first open and the last close into `startup` / `shutdown` where that applies | per open | `open` / `release`, `uart_ops.startup` / `shutdown` |
| `read` / `write` / `ioctl` | per call | | same names |
| `suspend(dev)` | system sleep, reverse table order; a failure aborts and resumes the devices already suspended | per sleep | `dev_pm_ops.suspend` |
| `resume(dev)` | wake-up, table order; errors are recorded, not fatal | per sleep | `dev_pm_ops.resume` |
| `remove(dev)` | unregistering a loadable driver; refused while the device is open | once per device | `remove` |

States of a device: unbound -> (probe ok) ready <-> suspended; a failed driver `init` or a failed `probe` -> failed, with the error kept; `open` on anything but ready returns "no device". A probe that returns "no such device" means "not present on this board" and is not reported as an error, as in Linux [V H2].

**The hardware bring-up must be re-runnable.** Linux asks a driver to be able to bring its device back from a full reset when resuming [V D16]. So write the hardware part of probe as a plain function on the config and data (`xxx_hw_init(cfg, data)`): `probe` calls it after identifying the device, `resume` calls it again when the power domain was off, error recovery may call it, and BL0 / BL1 call it directly without the driver model (3.7).

**About the mandatory `init` (see open question 1).** The frame gives `init` the Linux meaning: once per driver. With build-time binding a per-driver init has little to do, so for most built-in drivers the mandatory slot will name the shared "nothing to do" function. The project owner's list (init, open, close, read, write, ioctl) is word for word the operation set of RT-Thread's device interface (init, open, close, read, write, control), where `init` is per device and runs explicitly or at the first open [V* R1]. If that per-device meaning was intended, `probe(dev)` already is that callback in this layout (called exactly once per device at boot, mandatory in practice for anything with hardware); only the name differs. The design document should say which reading was chosen so that the owner can confirm it.

**Boot phases instead of initcall levels.** Two phases are enough: phase 0 before the scheduler starts (no blocking, polling only: clock controller, reset, pins, interrupt controller, system timer, console UART) and phase 1 in the first thread (everything else). Inside a phase the order is the device table order, which the generator sorts so that providers come before consumers (clock, DMA, bus controllers, then devices on those buses); this is the frame's replacement for deferred probe. If a provider failed, its consumers fail with a clear error instead of retrying. The phase of a device can be a generated split point in `kw_devices[]` (one index), so it needs no per-device field.

**Binding a loadable driver** (the frame's rule made concrete): the generator emits, for every board node that has a binding but no built-in driver, a RAM `struct kw_device` with `drv == NULL`, lists it in `kw_devices[]` at its place in the probe order and in `kw_unbound[]` with the hash of its compatible string. `kw_driver_register(drv)` calls `drv->init()`, then for every waiting device with `drv->compat` sets `dev->drv` and calls `probe`; a failed probe clears `dev->drv` again. `kw_driver_unregister(drv)` refuses while any of its devices is open, otherwise calls `remove` for each and then `exit()`. "Refused while open" replaces Linux's owner counting [V D38] and avoids the Linux situation where files stay usable after their device object was removed [V D14]. A module whose device is not described by the firmware at all would need a second entry point to add a device object of its own; nothing in the requirements asks for that.

**Interrupts and state.** The interrupt entry must reach the device without a search: a build-time table of {handler, `const struct kw_device *`} per interrupt line (ROM) is the equivalent of passing the state container as the last argument of the Linux interrupt request call [V D8].

### 3.4 Class tables

Sizes are [P]. All take `const struct kw_device *dev` as first argument (written just `dev` below to keep the listing short); a class core gets its table with `(const struct kw_xxx_ops *)dev->drv->class_ops`, which is valid for every bound device in the layout of 3.2.1. These tables are what the frame calls "class-specific ops"; the listing proposes their content.

```c
/* UART: 8 slots, 32 bytes. Ring buffers, blocking and the file operations are in the class core. */
struct kw_uart_config { uint32_t baud; uint8_t data_bits, parity, stop_bits, flow; };   /* 8 bytes */
struct kw_uart_ops {
    int  (*configure)(dev, const struct kw_uart_config *c);  /* Linux: set_termios                     */
    int  (*startup)(dev);                                    /* first open: enable receiver + IRQs     */
    void (*shutdown)(dev);                                   /* last close                             */
    void (*start_tx)(dev);                                   /* enable "transmitter ready" interrupt   */
    void (*stop_tx)(dev);
    int  (*tx_empty)(dev);                                   /* FIFO and shifter empty                 */
    void (*poll_out)(dev, uint8_t c);                        /* polled: console, panic, boot loaders   */
    int  (*poll_in)(dev);                                    /* polled: character or negative          */
};
/* driver -> core up-calls: kw_uart_rx_put(dev, c, status); int kw_uart_tx_get(dev, &c); kw_uart_tx_done(dev); */

/* I2C: 5 slots, 20 bytes; message is 12 bytes, same members as Linux i2c_msg. */
struct kw_i2c_msg { uint16_t addr; uint16_t flags; uint16_t len; uint8_t *buf; };  /* flags bit 0 = read */
typedef int (*kw_i2c_target_cb_t)(void *arg, uint8_t event, uint8_t *val);
struct kw_i2c_ops {
    int (*xfer)(dev, struct kw_i2c_msg *msgs, uint32_t num);     /* repeated START between messages; returns num or error */
    int (*set_speed)(dev, uint32_t hz);
    int (*recover)(dev);                                         /* optional: free a stuck bus       */
    int (*target_register)(dev, uint16_t own_addr, kw_i2c_target_cb_t cb, void *arg);  /* optional */
    int (*target_unregister)(dev);                                                     /* optional */
};
/* target events, same set and numbering as Linux: 0 read requested, 1 write requested,
 * 2 read processed, 3 write received, 4 stop. Called from interrupt context, one byte at a time. */

/* SPI: 3 slots, 12 bytes. */
struct kw_spi_config { uint32_t hz; uint8_t mode, bits, cs, flags; };           /* 8 bytes; mode bits 0/1 = CPHA/CPOL */
struct kw_spi_xfer   { const void *tx; void *rx; uint32_t len; };               /* 12 bytes per segment               */
struct kw_spi_mem_op { uint8_t cmd, addr_len, dummy_len, lines;                 /* 16 bytes                           */
                       uint32_t addr; uint32_t len; void *buf; };
struct kw_spi_ops {
    int (*setup)(dev, const struct kw_spi_config *c);
    int (*xfer)(dev, const struct kw_spi_xfer *x, uint32_t n, uint32_t flags);  /* chip select held across the n segments */
    int (*mem_exec)(dev, const struct kw_spi_mem_op *op);                       /* optional: native flash command engine  */
};

/* Clock controller: 4 slots, 16 bytes. Clocks are numbered at build time. */
struct kw_clk_ops {
    int      (*enable)(dev, uint32_t id);     /* may poll for PLL lock; callable with interrupts masked */
    void     (*disable)(dev, uint32_t id);
    uint32_t (*get_rate)(dev, uint32_t id);
    int      (*set_rate)(dev, uint32_t id, uint32_t hz);    /* optional */
};

/* DMA controller: 5 slots, 20 bytes; channel config 16 bytes. */
struct kw_dma_config { uintptr_t periph_addr; void (*done)(void *arg, int status); void *arg;
                       uint8_t dir, width, burst, req; };
struct kw_dma_ops {
    int (*config)(dev, uint32_t chan, const struct kw_dma_config *c);
    int (*start)(dev, uint32_t chan, uintptr_t src, uintptr_t dst, uint32_t len);  /* = prepare + submit + issue pending */
    int (*stop)(dev, uint32_t chan);                                               /* synchronous                        */
    int (*residue)(dev, uint32_t chan, uint32_t *bytes_left);
    int (*start_cyclic)(dev, uint32_t chan, uintptr_t buf, uint32_t len, uint32_t period);   /* optional */
};

/* eMMC host: 5 slots, 20 bytes. */
struct kw_mmc_cmd  { uint32_t arg; uint32_t resp[4]; uint8_t opcode; uint8_t flags; int8_t err; uint8_t retries; }; /* 24 bytes */
struct kw_mmc_data { void *buf; uint32_t blocks; uint16_t blksz; uint8_t flags; int8_t err; };                      /* 12 bytes */
struct kw_mmc_ios  { uint32_t clock; uint8_t bus_width, timing, power, voltage; };                                  /*  8 bytes */
struct kw_mmc_host_ops {
    int  (*request)(dev, struct kw_mmc_cmd *cmd, struct kw_mmc_data *data);   /* synchronous; data may be NULL */
    int  (*set_ios)(dev, const struct kw_mmc_ios *ios);                       /* clock 0 = gate the clock      */
    int  (*card_busy)(dev);                                                   /* data line 0 held low          */
    void (*hw_reset)(dev);                                                    /* optional: reset pin           */
    int  (*execute_tuning)(dev, uint32_t opcode);                             /* optional: HS200 only          */
};

/* Watchdog: 5 slots, 20 bytes. Timeout in milliseconds. */
struct kw_wdt_ops {
    int (*start)(dev);
    int (*stop)(dev);                         /* NULL: cannot be stopped */
    int (*ping)(dev);
    int (*set_timeout)(dev, uint32_t ms);     /* stores the value really achieved */
    uint32_t (*get_timeleft)(dev);            /* optional */
};

/* SPMI controller: 3 slots, 12 bytes: identical in shape to Linux. */
struct kw_spmi_ops {
    int (*cmd)(dev, uint8_t opcode, uint8_t sid);
    int (*read_cmd)(dev, uint8_t opcode, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len);
    int (*write_cmd)(dev, uint8_t opcode, uint8_t sid, uint16_t addr, const uint8_t *buf, uint32_t len);
};

/* General-purpose timer/counter: 4 slots, 16 bytes. (The system tick/alarm stays a direct board call.) */
struct kw_counter_ops {
    int (*start)(dev); int (*stop)(dev); uint32_t (*read)(dev);
    int (*set_alarm)(dev, uint32_t ticks, void (*cb)(void *arg), void *arg);
};

/* Flash-like storage (SPI NOR, eMMC raw area): 4 slots, 16 bytes: the role MTD has in Linux. */
struct kw_flash_ops {
    int (*read)(dev, uint32_t off, void *buf, uint32_t len);
    int (*prog)(dev, uint32_t off, const void *buf, uint32_t len);
    int (*erase)(dev, uint32_t off, uint32_t len);
    int (*sync)(dev);
};
```

Measured sizes of some class-core pieces [P] (Cortex-M0 / Cortex-M3, bytes of code): SPMI read and write helpers with the range checks and opcode choice 58 / 66 each, command helper 18 / 18; clock core with one use-count byte per clock: enable 72 / 88, disable 64 / 64, get rate 24 / 20, set rate 36 / 40; update-bits on a slow-bus register map 70 / 68; memory-mapped update-bits 12 / 12; poll-until-timeout 42 / 40. A class core of this kind is tens to a few hundred bytes; the heavy parts will be the UART buffering, the eMMC card protocol and the SFDP parser.

What the five file operations mean per class (written once, in the class core):

| Class | open / close | read | write | ioctl (examples) |
|---|---|---|---|---|
| uart | first open: `startup`; last close: `shutdown` | receive ring, blocking or not | transmit ring | set/get configuration, flush, error counters |
| i2c controller | - | one read message from the selected target | one write message | select target address, set speed, combined transfer |
| spi controller | - | half-duplex read | half-duplex write | set-up, multi-segment message |
| flash, eMMC | - | at the file position | program at the file position | erase range, geometry, (eMMC) select partition |
| watchdog | open starts | not supported | any write pings | set/get timeout, time left, stop |
| clock, DMA, SPMI controller, counter | used through their class calls inside the firmware; the five file slots name the shared stub functions (4 to 6 bytes each, once), apart from an optional query ioctl | | | |

Firmware-internal consumers (file system on flash, shell on a UART, PMIC driver on SPMI) call the class functions with the device pointer directly, as Linux in-kernel consumers do; the file operations are for the POSIX-style user modules.

### 3.5 Register access library (the "special register" library the user asked for)

| Piece | Shape | Linux model |
|---|---|---|
| accessors | inline `kw_read8/16/32(addr)`, `kw_write8/16/32(addr, value)` on volatile pointers | `readb` / `readw` / `readl` families [V D37] |
| bit and field macros | `KW_BIT(n)`, `KW_MASK(high, low)`, `KW_FIELD_GET(mask, value)`, `KW_FIELD_PREP(mask, value)`: the mask alone defines the field | `BIT`, `GENMASK`, `FIELD_GET`, `FIELD_PREP` [V H15] |
| modify | `kw_reg_update(addr, mask, value)`, set-bits, clear-bits | `regmap_update_bits`, `regmap_set_bits`, `regmap_clear_bits` [V H14] |
| wait | `kw_reg_poll(addr, mask, want, timeout_us)` | `readl_poll_timeout` [V H15] |
| FIFO | repeated read/write of one address | `readsl` / `writesl` [V D37] |
| slow-bus map | {read, write, bus device, address} + read, write, update-bits, bulk | regmap without cache [V H14] |

All of the first three rows are macros or inline functions and add no code by themselves. The frame names this library `kw/reg.h` (read / write / set / clear / update, field helpers, wait-for-bits with timeout) and routes the same inline functions to a simulated register bus on the host; the sibling notes `zephyr-structure.md` (its section 3.5) reach the same shape from the Zephyr side and add two points worth keeping: a read-modify-write of a register shared between cores or with an interrupt handler is not atomic and needs a lock, and field macros should require constant masks. The names used above are placeholders; the design phase should pick one set.

### 3.6 ioctl numbering

Use the Linux layout (number 8 bits, group 8 bits, argument size 14 bits, direction 2 bits [V H4]) with one group letter per class (`W` for the watchdog as in Linux [V H12]). The macros are evaluated at compile time, so this costs nothing, and the encoded size and direction let a future system-call gate (the optional user-module isolation) check and copy the argument without knowing each command. Follow the Linux advice for argument structures: fixed-width members, no pointers, no implicit padding [V D15]. Unknown command: one agreed error code.

### 3.7 Boot loaders (BL0 in 16 KB ROM, BL1)

Do not put the driver model into BL0. Write each driver in two layers: a hardware layer of plain functions on the const config and the data structure (`xxx_hw_init`, polled transfer functions, no kernel calls, no tables), and a thin model layer (`struct kw_driver`, class table, interrupt handling, blocking) that only the firmware links. BL0 calls the hardware layer directly, which lets the linker drop everything unused and the compiler inline across the call. Linux has the same split in miniature: polled console/debugger operations beside the interrupt-driven ones [V D33], and probe code that may live in a discardable section for devices that cannot be hot-plugged [V D6].

### 3.8 Linux concept to kw-rtos, one line each

| Linux | kw-rtos |
|---|---|
| `struct device_driver` + `struct platform_driver` + `module_init` / `module_exit` | `struct kw_driver` (const), including `init` / `exit` |
| `struct device` + `struct platform_device` + resources + `platform_data` | `struct kw_device` (const) + generated `cfg` beginning with `struct kw_res` + 4 bytes of state |
| `dev_get_drvdata()` | `dev->data` |
| bus `match()` + `of_match_table` | build-time binding by the generator; 32-bit hash of the compatible string for loadable drivers (frame) |
| `probe` returning "no such device" versus an error | same convention |
| `-EPROBE_DEFER` | not available: fix the table order |
| `file_operations` + `cdev` / `miscdevice` | the five file slots of `struct kw_driver` (filled with the class core's functions) + the `/dev` name table |
| `struct file` | `struct kw_file` |
| `dev_pm_ops` | `suspend` / `resume` in `struct kw_driver` |
| runtime PM get / put | first open / last close, optional use counter |
| `clk_get` + `clk_prepare_enable` | `kw_clk_enable(id)` with a build-time id |
| `dma_request_chan` + slave config + prepare + submit + issue pending | channel from the board description + `config` + `start` |
| `mmc_host_ops.request` + `mmc_request_done` | synchronous `request` |
| `i2c_transfer` / `i2c_algorithm.xfer` | `kw_i2c_xfer` / `kw_i2c_ops.xfer` |
| I2C slave events | the same five events |
| `spi_sync` / `transfer_one_message`; `spi_mem_exec_op` | `kw_spi_ops.xfer`; `kw_spi_ops.mem_exec` |
| `uart_ops` + serial core + tty | `kw_uart_ops` + UART class core |
| `spmi_controller` | `kw_spmi_ops` |
| `watchdog_ops` + watchdog core | `kw_wdt_ops` + small core |
| clock source + clock event device | existing board cycle counter + alarm [R] |
| regmap | slow-bus map without cache; plain accessors for on-chip registers |
| `readl` / `writel`, `GENMASK`, `FIELD_GET`, `readl_poll_timeout` | section 3.5 |
| `EXPORT_SYMBOL` + owner counts | exported symbol table (other topic) + "no unload while open" |

### 3.9 What every class contract must state

Lesson of 2.5 item 3: in Linux the calling context is written down for every operation, and most driver bugs in small systems come from leaving it implicit. For each slot of each table in 3.4 the header should say:

| Question | Why it matters here |
|---|---|
| From which context may it be called: thread only, also interrupt, also before the scheduler runs (phase 0 and boot loaders)? | phase-0 devices and BL0/BL1 have no scheduler; `poll_out`, clock `enable` and the SPMI/I2C paths used for power control may be needed with interrupts masked |
| May it block, and if it busy-waits, for how long at most? | the project's multi-core lock scheme makes long atomic sections expensive |
| Who owns the buffer, and until when? | DMA and asynchronous completion keep using a buffer after the call returns |
| How is completion reported: return value or callback, and in which context does the callback run? | Linux DMA callbacks run in a deferred context and may start the next transfer [V D20]; here the proposal is interrupt context (open question 8) |
| What does the return value count (bytes, messages, 0 / negative)? | Linux I2C returns the number of messages, SPI and MMC return status only [V D25], [V D29], [V H7] |
| Which lock does the class core hold while calling the driver? | so that drivers neither take it again nor assume it |

Suggested default [D]: a class core takes its per-device mutex in thread context and calls the driver with it held; data shared with the interrupt handler is protected by the kernel's interrupt lock or spinlock inside the driver; up-calls from the interrupt handler into the class core (received byte, next byte to send, transfer done) are documented as interrupt-safe and never block.

### 3.10 Traps to keep in view

1. **`init` has two meanings** in the sources of this design: once per driver in Linux and in the frame; once per device in RT-Thread, whose operation list the owner's mandatory list matches word for word. The frame's choice is workable either way (3.3), but the design document must say which reading was taken (open question 1).
2. **The structures of 3.2 / 3.4 are a binary interface** to separately built driver modules. A member added in the middle, a build-option-dependent member or a reordered table would break an existing module silently unless the ABI tag of the symbols that take these structures (`kw_driver_register`, the class cores' entry points) changes with them (3.2.2 remark 3). Linux gives no help here because it has no such stability.
3. **No deferred probe means the table order is load-bearing.** A wrong order shows up as a consumer failing at boot. The generator should check the provider references of every device and refuse cycles.
4. **Wide operation tables cost code even when unused**, because the linker keeps everything a referenced table points to. The Linux tables must not be copied slot for slot: counted in the 7.4.0 headers they have 25 (clock), 25 (DMA device), 27 (MMC host), 27 (UART) and 35 (file operations) function pointers [V H5], [V H6], [V H7], [V H10], [V H19].
5. **Do not port Linux drivers.** The upstream PL08x and PL330 DMA drivers are about 3,000 lines each and the DesignWare MMC drivers 2,800 to 3,500 lines on top of a 5,000-line SDHCI layer [V H6], [V H7], and they are GPL. Take the interface ideas; write the register code from the IP manuals.
6. **Names changed in Linux**: use the table in section 0 when comparing with older code or tutorials.
7. **The I2C target interface is byte-wise and runs in the interrupt path**; "read processed" is a prefetch, not an acknowledgement (2.4.4). A backend that treats it as an acknowledgement loses or repeats a byte.
8. **Suspend must assume the hardware state is gone** when the power domain was off: `resume` = clocks on + `init` + restore the few settings the driver cached [V D16 for the principle]. A driver whose `init` is not re-runnable cannot resume.
9. **eMMC**: the Linux request path is asynchronous with many optional hooks; the proposed synchronous `request` must still handle "busy after the response" (R1b) and data timeouts by itself, and must work as a polling loop for the boot loaders.
10. **SPI NOR dummy cycles**: SFDP gives clock cycles, a byte-oriented controller wants bytes; the conversion depends on the bus width of the dummy phase [V H9].
11. **`ioctl` arguments with embedded pointers** make later argument checking for isolated user modules hard; Linux recommends pointer-free, fixed-width structures [V D15].
12. **Watchdog units**: Linux counts seconds; an MCU watchdog usually needs milliseconds. Do not copy the unit together with the interface.

## 4. Open questions / unverified items

### 4.1 Decisions the design phase must take

1. **Meaning of the mandatory `init`**: once per driver (the frame, Linux) or once per device (RT-Thread-style, which the owner's list resembles). 3.3 shows that the frame's layout serves both readings, because `probe(dev)` is the per-device initialisation; what is open is only which callback the owner regards as "the mandatory init". State the choice in the design document for confirmation.
2. **Placement of the driver-data pointer**: const part of the device (3.2.1, saves 4 bytes of RAM and at least 4 bytes of image per device) or mutable part (the frame's wording). This is the only point where 3.2.1 departs from the frame.
3. **Argument of the file operations**: `struct kw_file *` as proposed (per-open position, flags, private pointer) or the bare device. This is owned jointly with the POSIX layer design.
4. **Frozen binary interface**: which structures of 3.2 and 3.4 loadable modules may touch directly and which only through exported functions, and which exported symbols' ABI tags cover which structure layouts. Fewer directly visible structures means more freedom to change the firmware later.
5. **`poll` / `select`**: if the POSIX layer needs readiness waiting, a sixth file operation (or a standard ioctl) must be reserved now because of item 4.
6. **Controller IP for UART, I2C, SPI and SPMI is not known.** The class contracts of 3.4 must be checked against the real blocks. Typical traps: an I2C block that cannot send a zero-length message or an arbitrary sequence of messages (Linux expresses these as adapter "quirks" [V D25]); an SPI block that releases chip select by itself when its transmit FIFO runs empty, so that "chip select held across segments" needs a GPIO ([M], seen with some controller IP).
7. **eMMC speed modes**: if HS200 is not required, `execute_tuning` and everything behind it can be left out.
8. **DMA completion context**: proposed as interrupt context with permission to start the next transfer (Linux uses a deferred context [V D20]); the interaction with the project's multi-core lock scheme must be defined.
9. **Suspend policy** for devices that must stay on (console, wake-up sources) and for devices bound at run time: it needs a static per-device property (a bit in the generated config, or one more split index in `kw_devices[]`); the policy itself is open.
10. **User-module isolation (off by default)**: when it is on, buffers of read/write/ioctl come from unprivileged memory and must be validated; 3.6 keeps that possible.

### 4.2 Items not verified in a primary source this session

| Item | Status |
|---|---|
| How SPMI command opcodes carry the byte count, address or data in their low bits | [M] inference from the spacing of the base opcodes; the MIPI SPMI specification is not public |
| JEDEC JESD216 (SFDP) itself | not fetched; the SFDP facts in 2.4.5 are what the Linux parser does [V H9] |
| eMMC protocol facts (command numbers are Linux's constants [V H7]; nothing was checked against JEDEC eMMC) | belongs to the eMMC research topic |
| PrimeCell ID register offsets 0xFE0..0xFFC | derived from "last 0x20 / 0x10 bytes of the region" [V H18] plus the usual 4 KB region size [M]; confirm in the Arm TRMs |
| Meaning of the `_sync` initcall variants; that ID tables end with a zeroed entry; `device_get_match_data`; that subsystem cores usually register at the `subsys` level | [M] |
| How `poll` puts the caller to sleep on the registered wait queues | [M] |
| Linux modules being tied to one kernel build (no stable in-kernel binary interface) | [M] |
| Meaning of `REGCACHE_FLAT_S`; the parenthesised explanations in the `regmap_config` table | [M] |
| Old names `hw_reset`, `round_rate` as former members | [M] that they existed under those names; their absence in 7.4.0 is [V] |
| Smaller explanatory statements tagged [M] where they occur: link order inside an initcall level; effect of the deferred-probe timeout; "DDB" expansion; one-line meanings of three I2C message flags; glosses of three spi-mem controller operations; composition of the "composite" clock type and "most clock drivers are tables"; the typical clock consumer sequence; what fills the lines of the Linux DMA drivers; parts of the MMC layer behaviour summary and the flash/eMMC device-node row; the `/dev/ttyS*` name; meaning of `C3STOP`; the advice on explicit barriers; the SPI chip-select trap | [M] |
| Zephyr device structure and RT-Thread device operations | [V*]: read through a summarising tool, not the raw pages |
| Rendered documentation for SPMI, regmap and device classes | not found (HTTP 404); headers were used instead |
| Prototype sizes | [P]: scratch code written for these notes; a real implementation with locking and argument checks will be somewhat larger |

### 4.3 Things looked for and not found

- A DMA-250 driver in the Linux tree: `drivers/dma` has `arm-dma350.c` (DMA-350, 669 lines, memory-to-memory copy and fill only) and nothing named for DMA-250 [V H6].
- A prose document describing `struct mmc_host_ops`: the MMC documentation index lists only device attributes, partitions, asynchronous requests, the test framework and tools [V D22]; the header is the reference.

## Appendix A. Prototype behind the [P] numbers of 3.2.2

Kept here so that the size figures can be reproduced; it is scratch code written for these notes, **not** project code. It has no locking (a real version must protect the open count and the binding of waiting devices) and no boot phases. Build: `arm-none-eabi-gcc -std=c11 -Os -Wall -Wextra -Werror -mthumb -ffreestanding -ffunction-sections -fdata-sections -mcpu=cortex-m0` (or `cortex-m3`), with `KW_CFG_DEV_DYNAMIC` 0 or 1, against the structures of 3.2.1 (error codes are small negative constants; the four flag bits are 0x01 bound, 0x02 ready, 0x04 suspended, 0x08 failed).

```c
/* generated tables */
extern const struct kw_driver *const kw_drivers[];  extern const uint32_t kw_driver_count;
extern const struct kw_device *const kw_devices[];  extern const uint32_t kw_device_count;   /* probe order */
extern const struct kw_devname kw_devnames[];       extern const uint32_t kw_devname_count;
#if KW_CFG_DEV_DYNAMIC
extern const struct kw_unbound kw_unbound[];        extern const uint32_t kw_unbound_count;
#endif

static void dev_fail(const struct kw_device *dev, int r)
{
    dev->state->flags = KW_DEV_FAILED;
    dev->state->err = (int8_t)r;
}

static int dev_probe(const struct kw_device *dev)
{
    const struct kw_driver *drv = dev->drv;
    int r = drv->probe ? drv->probe(dev) : KW_OK;
    if (r == KW_OK)
        dev->state->flags = KW_DEV_BOUND | KW_DEV_READY;
    else
        dev_fail(dev, r);
    return r;
}

int kw_dev_init_all(void)
{
    uint32_t i, j;
    int failed = 0;
    for (i = 0; i < kw_driver_count; i++) {
        int r = kw_drivers[i]->init();
        if (r != KW_OK)                                 /* its devices never probe */
            for (j = 0; j < kw_device_count; j++)
                if (kw_devices[j]->drv == kw_drivers[i])
                    dev_fail(kw_devices[j], r);
    }
    for (j = 0; j < kw_device_count; j++) {
        const struct kw_device *dev = kw_devices[j];
        if (!dev->drv)                                  /* waits for a loadable driver */
            continue;
        if ((dev->state->flags & KW_DEV_FAILED) || dev_probe(dev) != KW_OK)
            failed++;
    }
    return failed;
}

static int str_eq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

const struct kw_device *kw_dev_find(const char *name)
{
    uint32_t i;
    for (i = 0; i < kw_devname_count; i++)
        if (str_eq(kw_devnames[i].name, name))
            return kw_devnames[i].dev;
    return NULL;
}

int kw_dev_open(struct kw_file *f, const struct kw_device *dev, uint16_t flags)
{
    int r;
    if (!(dev->state->flags & KW_DEV_READY))
        return KW_ENODEV;
    f->dev = dev; f->flags = flags; f->pos = 0; f->priv = NULL;
    r = dev->drv->open(f);
    if (r == KW_OK)
        dev->state->opens++;
    return r;
}

int kw_dev_close(struct kw_file *f)
{
    const struct kw_device *dev = f->dev;
    int r = dev->drv->close(f);
    dev->state->opens--;
    f->dev = NULL;
    return r;
}

int kw_dev_read(struct kw_file *f, void *buf, uint32_t len)        { return f->dev->drv->read(f, buf, len); }
int kw_dev_write(struct kw_file *f, const void *buf, uint32_t len) { return f->dev->drv->write(f, buf, len); }
int kw_dev_ioctl(struct kw_file *f, uint32_t cmd, void *arg)       { return f->dev->drv->ioctl(f, cmd, arg); }

void kw_dev_resume_all(void)
{
    uint32_t j;
    for (j = 0; j < kw_device_count; j++) {
        const struct kw_device *dev = kw_devices[j];
        struct kw_devstate *st = dev->state;
        if (!(st->flags & KW_DEV_SUSPENDED))
            continue;
        if (dev->drv->resume && dev->drv->resume(dev) != KW_OK)
            st->flags |= KW_DEV_FAILED;
        st->flags &= (uint8_t)~KW_DEV_SUSPENDED;
    }
}

int kw_dev_suspend_all(void)
{
    uint32_t j = kw_device_count;
    while (j-- > 0) {
        const struct kw_device *dev = kw_devices[j];
        struct kw_devstate *st = dev->state;
        int r;
        if (!(st->flags & KW_DEV_READY))
            continue;
        r = dev->drv->suspend ? dev->drv->suspend(dev) : KW_OK;
        if (r != KW_OK) {
            kw_dev_resume_all();
            return r;
        }
        st->flags |= KW_DEV_SUSPENDED;
    }
    return KW_OK;
}

#if KW_CFG_DEV_DYNAMIC
/* Devices waiting for a loadable driver are RAM objects listed in kw_unbound[] and
 * also present in kw_devices[] (so suspend/resume order covers them). */
int kw_driver_register(const struct kw_driver *drv)
{
    uint32_t i;
    int bound = 0;
    int r = drv->init();
    if (r != KW_OK)
        return r;
    for (i = 0; i < kw_unbound_count; i++) {
        struct kw_device *dev = kw_unbound[i].dev;
        if (dev->drv || kw_unbound[i].compat != drv->compat)
            continue;
        dev->drv = drv;
        if (dev_probe(dev) == KW_OK)
            bound++;
        else
            dev->drv = NULL;
    }
    if (!bound && drv->exit)
        drv->exit();
    return bound ? bound : KW_ENODEV;
}

int kw_driver_unregister(const struct kw_driver *drv)
{
    uint32_t i;
    for (i = 0; i < kw_unbound_count; i++)
        if (kw_unbound[i].dev->drv == drv && kw_unbound[i].dev->state->opens)
            return KW_EBUSY;
    for (i = 0; i < kw_unbound_count; i++) {
        struct kw_device *dev = kw_unbound[i].dev;
        if (dev->drv != drv)
            continue;
        if (drv->remove)
            drv->remove(dev);
        dev->state->flags = 0;
        dev->drv = NULL;
    }
    if (drv->exit)
        drv->exit();
    return KW_OK;
}
#endif

int kw_drv_init_none(void) { return KW_OK; }
int kw_fop_ok(struct kw_file *f) { (void)f; return KW_OK; }
int kw_fop_no_read(struct kw_file *f, void *buf, uint32_t len) { (void)f; (void)buf; (void)len; return KW_ENOSYS; }
int kw_fop_no_write(struct kw_file *f, const void *buf, uint32_t len) { (void)f; (void)buf; (void)len; return KW_ENOSYS; }
int kw_fop_no_ioctl(struct kw_file *f, uint32_t cmd, void *arg) { (void)f; (void)cmd; (void)arg; return KW_ENOSYS; }
```

Result: 508 bytes (Cortex-M0) / 494 bytes (Cortex-M3) of code without the run-time binding part; 750 / 722 bytes with it; no RAM in the core itself.

The second prototype (variant P of 3.2.3: per-device `init`, per-class file-operation table, const device entries plus a 4-entry RAM binding table consulted by every dispatch) measured 430 / 422 bytes without and 764 / 766 bytes plus 32 bytes of RAM with run-time binding. Its source is not reproduced; the differences from the code above are the ones listed in 3.2.3.
