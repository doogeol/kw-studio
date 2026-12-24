# kw-rtos design: thin layers (call paths as in Zephyr)

Area `thin-layers`, 2026-12-24. Orders behind it: `decisions/shared.md` section 21, entry 11:20 (seven points, binding) and the three messages of the owner
of about 11:00 (POSIX is heavy, calls into kernel, subsystems and drivers cost too much, function pointers; loadable modules; exported symbols).
**The decisions of `decisions/shared.md` 21, entry 13:25, answer its section 15 and win over it; they are carried in and marked "(13:25)".** "(INT-n)" marks the corrections of the
integration review of 2026-12-24 (drivers and storage), which win over older text here.
**Places marked "(IP-n)" carry correction n of the integration review of modules, programs, POSIX and isolation (2026-12-24); the same marks stand in the area documents.**
**This document wins over the area documents wherever it differs from them; section 12 lists the changed places, and the test of removed names at its end finds what a list misses.** Firmware only (`SEPARATION.md`).

Tags. **[M]** measured in `research/call-cost.md`: the layers of the present design as Cortex-M0 code on `scripts/kwemu`. **[T]** measured by a model on
kwemu, in `research/thin-layers.md` or here (`design/tmp-thin/design/`: `thin.py`, `exp/scan.py`, `exp/tx_wait_lock.py`, the compile checks in `exp/`), or by the adversarial check of this
design (`design/tmp-thin/check/e1` to `e13`, cited as [T check/eN]; its findings as TLC-nn). **[C]** counted from a
listing. **[E]** computed from such numbers. Cycles are Cortex-M0, one core, `-Os`, zero wait states, nobody else active, unless the text says otherwise.
"Window" = from the argument set-up in the caller to the instruction after the return, as in [M]. No chip was used for any number.

## 0. Result

1. **One interface, called directly.** Kernel functions and class functions are ordinary C functions; built-in code and modules call them by name.
   POSIX is a library on top (`KW_CFG_POSIX`, default 0) and nothing below it knows it.
2. **A driver call is one jump: `dev->api->op(dev, ...)`.** The table of the class hangs on the device (first member). `struct kw_driver` keeps the life
   cycle only: `isr probe remove suspend resume api`, 24 B instead of 52. `open close read write ioctl`, `struct kw_ofile`, `KW_IOC*`, `/dev` paths and
   ten `KW_CFG_<CLASS>_FILE` options are gone; section 2.4 says for each of the 36 ioctl numbers which function replaces it.
3. **No binding without the table.** Measured gain 3 cycles per call on M0 (28 against 25 [T]), 4 on M3 [C]; it needs global names for every driver
   operation, a generated header, two forms of every class function and a doubled test matrix. That fails the owner's condition (no extra machinery),
   so one form exists, as in Zephyr (2.5).
4. **Modules call the firmware through a literal and `BLX`** (`-mlong-calls`): +1 cycle on M0 instead of +18, +2 instead of +5 on M3 [T], 37 % less
   import RAM on M0, loader engine and file format unchanged. D1 and D2 of `modules-symbols.md` are replaced (3.1).
   **One path gets longer on M0:** a one-jump class call from a MODULE costs 40 cycles against 28 today (26 built in) [T check/e3], because the
   module calls a real copy of the function instead of compiling the table access in; 2.2 gives the reasons, N5 the decision (13:25: it stays).
5. **Exports are marked beside the function**: `KW_EXPORT(group, name);`. The tool finds the lines by preprocessing the sources of the image, so a
   component or an option that the image does not have exports nothing (the reason D9 gave against such lines). Groups by purpose; an image takes all,
   a list, or exactly what named modules import (section 4).
6. **Descriptors exist for files and the console only.** No table of their own: descriptor `3 + i` is file object `i`. No lock, no reference count
   and no mutex in the POSIX layer; the file system's own mutex is the one lock of a file call (section 5).
7. **Locks and checks once.** Serial write: one spinlock round trip and one state test per 16 bytes instead of a mutex, a "may I block" test and a
   lock, a state test and a table call per byte; the port's mutex is taken only by a writer that must wait. The SPI NOR driver locks its bus
   once per operation instead of twice. The partition layer loses its second table (section 6).
8. **Kernel:** on one core the spinlock, `kw_thread_self()` and the atomic functions are inline for built-in code; `memcpy` and `memset` move words; the interrupt entry loads the device from one
   table (section 7). No option is added; eleven are removed.
9. **A budget per path is a test** (`tests/emu/paths`, section 10): cycles, bytes and the masked stretch as limits; indirect jumps, locks and
   reads of the device state as exact numbers; measured on kwemu at every `check-emu`. A later change that exceeds a limit or changes an exact
   number fails the build.

| Path (window, M0, one core) | Before [M] | After | Source of "after" |
|---|---|---|---|
| class call above the driver's function (`kw_wdt_feed`) | +5 | +3 | [T] 30 -> 28, direct call 25 |
| `kw_serial_write()` 1 B / 16 B, built in | 511 / 1,861 | about 130 / 370 | [T] model 109 / 349, + length and flag tests and caller [E] |
| each further byte of a serial write | 90 | 16 | [T] |
| the same from a program | 529 / 1,879 | about 131 / 371 | + 1 for the import [T] |
| `write(1, buf, n)` 1 B / 16 B from a program | 879 / 2,229 | about 175 / 500 | [E]: descriptor 32 [T], line-feed scan 6 per byte, serial write |
| the same, two cores with the software lock | 2,146 / 6,424 | about 390 / 720 | [E]: one spinlock round trip more costs 192 [T] |
| `printf("%d\n", 12345)` from a program | 3,158 | about 1,150 | [E]: no `memset` (327), no call per character, two serial writes |
| `read()` of 16 cached bytes of a file, program | 1,088 | about 690 | [E]: descriptor 67 [T], copy 74 [T], one mutex |
| import call, module into firmware | +18 | +1 | [T] |
| one-jump class call from a module (`kw_wdt_feed`), whole caller | 28 | 40 | [T check/e3]; built in 26; the one path that gets longer (2.2) |
| interrupt line to the driver's handler | 71 | 63 | [T] dispatch 47 -> 39 |
| received byte to the return of `kw_serial_read()` | 1,665 | about 1,500 | [E] |
| `memcpy()` 16 B / 512 B | 204 / 6,156 | 74 / 1,314 | [T] |
| longest masked stretch of a 16-byte serial transfer | 947 | about 300 | [T] driver loop 277 |

Where the owner's assumption does not hold: on Cortex-M0, M3 and M4 an indirect call is not dearer than a direct one (`BLX` 3 cycles, `BL` 4 on M0;
both 1 + P on M3). What costs is in front of it and around it: dependent loads (2 cycles each), wrappers that are not inlined (13), locks (19 to 247 per
round trip) and repeated tests. Of the 879 cycles of a one-byte `write()` the pointers themselves were about 10. For the M7 the cost of a wrong
prediction is not published and not measurable here; the design leaves one indirect jump per driver call and removes every other one from the paths.

## 1. The picture for a user

| Use | Call | Code between the caller and the work | Indirect jumps | Locks of the layer |
|---|---|---|---|---|
| kernel service | `kw_sem_give(&s)`, `kw_mutex_lock(&m, t)`, `kw_thread_sleep(n)` | none: the function itself | 0 | its object lock |
| device, one-jump function | `kw_wdt_feed(dev)`, `kw_flash_read(dev, off, buf, len)`, `kw_clk_enable(&clk)` | built in: nothing (inline). Module: one small function of the class core | 1 | none (the driver's own) |
| device, function of a class core | `kw_serial_write(dev, buf, len)`, `kw_spi_transfer(bus, cfg, bufs, n)`, `kw_i2c_write_read(...)`, `kw_spmi_read(...)`, `kw_emmc_read(...)`, `kw_dma_start(...)` | the core function: arguments, state, one lock | 1 per transfer or burst | 1 |
| a bus held for several transfers | `kw_spi_lock(bus)`, then `kw_spi_transfer_held(bus, cfg, bufs, n)` as often as needed, `kw_spi_unlock(bus)` | the core function without its lock: arguments, owner of the lock, state | 1 | 1 mutex per sequence, none per transfer |
| storage by partition | `kw_part_read(p, unit, buf, count)` | window check, branch on the class of the device | 1 | none (the device's) |
| file | `kw_fs_open/read/write/close()` on `kw_fs_root()`; with POSIX `open read write lseek close` | POSIX: descriptor check, then the same `kw_fs_*` | 0 | 1 mutex (file system) |
| console text | `kw_console_write()` (polled, built-in code); with POSIX `printf`, `write(1, ...)` | POSIX: line feed to CR LF, then `kw_serial_write()` | 1 per 16 B | 1 spinlock per 16 B |

- **How code names a device.** Built-in code: `&kw_dev_<label>`, `KW_DT_ALIAS_<NAME>`, `KW_DT_CONSOLE` (constants of the image, no lookup). A module:
  `kw_dev_find("<alias>")` once at start (the names of `/aliases` in the devicetree; 8 B per alias in the image), then `kw_dev_get(dev)` if the device may
  be driven by a loadable driver (3.4; not in a program that is to run isolated: section 9, IP-2). A derived board keeps the alias and changes what stands behind it, so one module file serves the family.
- **Which to use.** The native calls are the normal interface, also in the samples. A class core function when several users share the device;
  `kw_spi_lock()` and `kw_spi_transfer_held()` for a sequence of SPI transfers; the POSIX names when a program is to be portable C (`printf`, files): they are aliases of `kw_posix_*` functions, cost
  nothing when `KW_CFG_POSIX` is 0, and a program that does not call them imports nothing of them (3.5).
- **From a module** a call of a real function (kernel service, class core) costs one more cycle on M0 (two on M3): the import is a literal of
  the caller, no code runs in between (3.1). A one-jump function costs 14 more on M0 (the literal and the frame of its real copy; 2 on M3, where
  the copy ends in a jump): 40 cycles for the whole caller against 26 built in and 28 for a module of the present design, which compiles the
  table access in [T check/e3]. That one path is slower than today (2.2; 13 item 11; N5).
- **With isolation on** an isolated program reaches the same names through gates (section 9); without the option nothing of it exists.

```c
/* a loadable program without POSIX: 3 imports, no descriptor, no veneer */
int main(int argc, char **argv)
{
    const struct kw_device *uart = kw_dev_find("uart1");        /* once */
    (void)argc; (void)argv;
    if (uart == NULL || kw_dev_get(uart) != KW_OK) return 1;
    (void)kw_serial_write(uart, "ready\r\n", 7);                 /* literal + BLX, core function, one jump into the driver */
    kw_dev_put(uart);
    return 0;
}
```

## 2. The driver call

### 2.1 Device and driver (`include/kw/device.h`)

```c
struct kw_driver {                                  /* const, one per driver: 24 B (was 52) */
    int  (*isr)(const struct kw_device *dev);       /* interrupt: every line of the device; 1 = it had work, 0 = none.
                                                     * NULL only if the binding has no "isr": true */
    int  (*probe)(const struct kw_device *dev);     /* the init function of a device: once per device; boot or thread; lines off */
    void (*remove)(const struct kw_device *dev);    /* thread; lines off; must not fail; NULL = nothing to do */
    int  (*suspend)(const struct kw_device *dev);   /* thread; lines still on; < 0 refuses; NULL = nothing to do */
    int  (*resume)(const struct kw_device *dev);    /* thread; lines off; like probe; NULL = nothing to do */
    const void *api;                                /* &<driver>_api; NULL for class none */
};
struct kw_device {                                  /* 20 B (was 16), and 4 B of RAM for the state */
    const void *api;                /* const struct kw_<class>_ops * of the driver that serves the device; NULL only for class none */
    const void *cfg;                /* const struct <driver>_cfg *; NULL if the binding has no fields */
    void *data;                     /* struct <driver>_data *, zeroed RAM; NULL if the driver has none */
    struct kw_devstate *state;
    const struct kw_driver *drv;    /* NULL: waits for a loadable driver */
};
#define KW_API(dev, type) ((const type *)(dev)->api)        /* replaces KW_CLASS_OPS() */
extern const void *const kw_api_none[KW_API_NONE_OPS];      /* 16 entries (INT-13): one function that returns KW_ENODEV */
```

- **Gone:** `struct kw_ofile`, `KW_IOC*`, `struct kw_ioc_geometry`, `kw_dev_open() _close() _read() _write() _ioctl()`, the five default functions
  `kw_drv_*_ok / _nosup`, and of `struct kw_driver` the members `init open close read write ioctl exit class_ops`. `init` and `exit` (once per driver) had
  no user: every driver of the designs names `kw_drv_init_ok`, and a loadable driver has the `init()` and `exit()` of its module.
- **Unchanged declarations:** `struct kw_devstate`, `kw_dev_init() _find() _find_class() _get() _put() _is_ready() _state() _error()` (for a module see 3.2 and 3.4 item 3: IP-1, IP-2), `kw_pm_*`,
  `kw_driver_register() _unregister() _unregister_range()`, the states `KW_DEV_*`.
- **One new name per driver:** the table is `const struct kw_<class>_ops <driver>_api = { ... };` with external linkage. The generator declares it in
  `kw/dtcfg/<driver>.h` and writes `{ &<driver>_api, cfg, data, &state, &kw_drv_<driver> }` for each device; for a driver of class `none` it declares nothing and writes NULL (that class has no table type and no class function; a
  case of the generator tests). (Zephyr hands the table to its device macro
  in the driver file; here the generator writes the device objects, so the table needs a name the generator can form.)
- **A device that waits for a loadable driver** is an object in RAM, `{ kw_api_none, cfg, data, &state, NULL }`. A call on it returns -14 instead of
  jumping through address 0 into the ROM, which is what `dev->drv->class_ops` did. `kw_api_none` (72 B) exists only in images with
  `KW_DT_NUM_UNBOUND > 0`; every class core asserts that its table is not longer (INT-13). Calling its one function through pointers of other types is outside ISO C; on the Arm and RISC-V calling conventions it is
  exact (arguments ignored, result in the first register). The six one-jump functions that return `uint32_t` (for example `kw_clkdev_get_rate()`,
  `kw_hwtimer_get_freq()`, `kw_wdt_time_left()`, `kw_wdt_status()`) return 0xFFFFFFF2 there, not the 0 that their contracts give for "unknown" or
  "not running" [T check/e12]. Rule: the user of such a device calls `kw_dev_get()` first (3.4; it answers `KW_ENODEV` while no driver is bound)
  and makes no query without it. A refusing table per class with a second function that answers 0 would remove the trap for one table and 8 B
  per class; not built.
- **`dev->api` is written in three places**, each time together with `dev->drv`. Bind, in `kw_driver_register()`: `table_ok()`, a device with
  interrupt lines needs `drv->isr`, then the reserved data of the device is zeroed (INT-06), then `dev->api = drv->api` (class none: `kw_api_none` stays, INT-14); `dev->drv = drv`, then `probe()`. A `probe()` of a loadable driver that fails:
  `dev->api = kw_api_none; dev->drv = NULL` (the implemented failure path clears only `drv`; the loader frees the block next, and a class call,
  which tests no state, would jump into it). Unbind: lines off and synced, `remove()`, `dev->api = kw_api_none; dev->drv = NULL`. A built-in
  device whose probe fails keeps its table: the code stays in the image and driver rule 6 answers `KW_ENODEV`.
- **Bytes:** a board with D devices and R drivers: `+4 D - 28 R` (12 devices, 8 drivers: -176 B); driver core about -300 B [E: the file calls are
  32 B each + 30 shared (research 3.1), plus open, close and five default functions]; no file functions per class (20 B per class with
  `KW_CFG_DRIVER_MODULES`, which was the default configuration; its default is 0 now: INT).

### 2.2 The class function

```c
/* kw/linker.h */
#ifdef KW_MODULE_BUILD
#define KW_THIN                                         /* a module calls the real function, which the class core exports */
#else
#define KW_THIN inline __attribute__((always_inline))   /* built-in code: the body in place */
#endif

/* kw/drivers/watchdog.h */
KW_THIN int kw_wdt_feed(const struct kw_device *dev);   /* the prototype: one line for both views, so they cannot differ */
#ifndef KW_MODULE_BUILD
KW_THIN int kw_wdt_feed(const struct kw_device *dev) { return KW_API(dev, struct kw_watchdog_ops)->feed(dev); }
#endif

/* drivers/watchdog/watchdog_core.c */
#if KW_CFG_MODULES
KW_EXPORT_THIN(watchdog, kw_wdt_feed);                  /* this file holds the real function (C11 6.7.4p7), and exports it */
#endif
```

Checked with GCC 13.3 for Cortex-M0 and M3 and with the host compiler, project warnings as errors [T: `exp/thin2*`]. Built-in caller:
`ldr r3,[r0]; ldr r3,[r3,#4]; blx r3` (two loads, one jump, no function). Module: `ldr r3,[pc,#8]; blx r3` into the real function, which is the
same three instructions (M3: ending in `bx r3`; M0: with `push` / `pop`, 13 cycles, because GCC makes no tail call on ARMv6-M).
An optional operation: `{ const struct kw_x_ops *o = KW_API(dev, struct kw_x_ops); return o->stop != NULL ? o->stop(dev) : KW_ENOTSUP; }`.
`kw_wdt_stop()` begins with `#if KW_CFG_WDT_NOWAYOUT` `return KW_EPERM;` (a compile-time branch in the inline form and in the real copy, 0 cycles
with the option off): the option lived only in the file close and in the stop ioctl, which are gone, and any module could otherwise stop the
watchdog of a product that set it. A driver's own suspend calls its static stop function. The test row of bus-class moves to `kw_wdt_stop()`.

A module gets a real function, although the inline form would be 14 cycles shorter on M0, for three reasons. (1) Isolation with the same
names (point 5 of the order): the loader can put a gate in the place of an imported function, not in the place of a table access that the program
compiled in, and one module file must run with and without isolation. (2) No module compiles the layout of an operations table: a class may append
an operation without refusing the programs that use the class (4.4). (3) The tokens `kw_<class>_abi` and `KW_MODULE_NEEDS()` leave the class headers.
The three state functions of `kw/device.h` have the same form for reason (1) (3.2; IP-2).

**The price, stated openly.** Whole caller on M0 [T check/e3]: built in 26 cycles; a module of the present design 28 (it compiles the table access
`dev->drv->class_ops` in); a module of this design 40 (with four arguments: 21 / 23 / 35). So one path, the one-jump class call from a module on
ARMv6-M, gets 12 cycles longer than it is today, on the kind of call the owner asked to shorten. Every other call of a module gets 17 shorter
(3.1), and on M3, M4 and M7 the copy ends in `bx r3`, so the difference to built-in code is the literal (2 cycles). Decision: the real copy stays,
for reasons (1) and (2). Cheaper forms that were not chosen: a hand-written copy `ldr r3,[r0]; ldr r3,[r3,#n]; bx r3` (7 cycles instead of 16,
about 31 for the caller; only for operations with at most three argument words, and it needs the offset of every operation as a number that the
assembler can read); the table access compiled into driver modules only (26; two kinds of module builds, and the class tokens come back).
Decided (N5, 13:25): the real copy stays; the owner is told, and the inline form (26) stays possible later.

Three kinds of class functions, one rule each:
1. **One-jump functions for consumers** (`KW_THIN`, exported for modules): clock `kw_clkdev_enable disable get_rate set_rate` (group `clock` has `get_rate` only, the other three are in `clock_drv`: a program that is
   killed would leave an enable count behind, a driver has its `remove()`; INT-07); timer: the five of
   bus-class 3.5 (for a module two of them are the functions of 3.4 item 4 under the same names); watchdog `kw_wdt_start feed set_timeout stop
   get_timeout time_left status`; flash `kw_flash_read geometry write erase`; block `kw_block_read write geometry sync`. The kernel's one-core
   forms use the same pattern (section 7).
2. **One-jump functions of a class core only** (`static inline __attribute__((always_inline))`, inside `#ifndef KW_MODULE_BUILD`, never exported):
   `kw_uart_fifo_fill fifo_read configure`; `kw_i2c_ctlr_xfer set_speed recover`, `kw_spi_ctlr_transfer`, `kw_spmi_ctlr_cmd read_cmd write_cmd`
   (bus-class: "called by the core with the bus lock held and the arguments checked"; no consumer and no module calls them, 6.2);
   `kw_mmc_request set_ios card_busy hw_reset`; the three DMA operations.
3. **Functions with a body in the class core** (`kw_serial_write`, `kw_spi_transfer`, `kw_spi_transfer_held`, `kw_emmc_read`, `kw_dma_start`, `kw_part_read`, ...): real
   functions for everybody, exported by a line beside them. Nothing is wrapped around them.

**Readiness is tested once, under the lock that protects the hardware.** One-jump functions do not test the state. A class with a core tests in the
core (section 6). A class without one relies on driver rule 6 (after its lock an operation asks `kw_dev_is_ready()`), which was already the test that
decides. The tests in `kw_dev_read() / _write()` and their `file_ok()` are gone with those functions.

### 2.3 What a driver still has

```c
const struct kw_watchdog_ops xwdt_api = {           /* static functions; mandatory operations first, by designated initialiser */
    .start = xwdt_start, .feed = xwdt_feed, .set_timeout = xwdt_set_timeout,
};
const struct kw_driver kw_drv_xwdt = { .probe = xwdt_hw_init, .resume = xwdt_hw_init, .api = &xwdt_api };
```

`probe` (the device init function), `remove`, `suspend`, `resume`, `isr`, the table, `<driver>_hw_init()`. Driver rule 12 becomes: "the driver object
names `probe` and `api`; the table is `<driver>_api` with the mandatory operations of its class". Rules 1 to 9, 11 and 13 stand. A loadable driver:
`kw_<class>_driver_register(&kw_drv_x, KW_DT_COMPAT_X)` in the `init()` of its module, as before.

### 2.4 Every ioctl

| ioctl | Decision |
|---|---|
| `KW_IOC_GEOMETRY` | goes: `kw_part_geometry()`, `kw_flash_geometry()`, `kw_block_geometry()`, `kw_emmc_get_info()` exist |
| `KW_IOC_SYNC` | goes: `kw_part_sync()`, `kw_block_sync()`, `kw_emmc_sync()`, `kw_storage_sync_all()`, `kw_serial_flush()`; files `kw_fs_sync()` |
| `KW_CLK_IOC_GET_RATE`, `_SET_RATE` | go: `kw_clkdev_get_rate()`, `kw_clkdev_set_rate()`; `struct kw_clk_ioc_rate` goes |
| `KW_UART_IOC_GET_CONFIG` | function: `int kw_serial_get_config(const struct kw_device *dev, struct kw_uart_config *cfg);` (the port's copy, under its lock) |
| `KW_UART_IOC_SET_CONFIG`, `_FLUSH`, `_RX_AVAIL` | go: `kw_serial_configure()`, `kw_serial_flush()`, `kw_serial_rx_avail()` |
| `KW_UART_IOC_GET_STATS` | function: `int kw_serial_get_stats(const struct kw_device *dev, struct kw_uart_stats *st);` |
| `KW_UART_IOC_SET_TIMEOUT` | goes: `kw_serial_read()` takes the time-out with every call |
| `KW_UART_IOC_SET_OFLAGS`, `KW_UART_ONLCR` | go: the POSIX console translates the line feed itself (5) |
| `KW_TIMER_IOC_GET_FREQ`, `_GET_COUNT` | go: the one-jump functions of `get_freq` and `read` |
| `KW_I2C_IOC_SET_ADDR` | goes (the address comes with every call) |
| `KW_I2C_IOC_SET_SPEED`, `_RECOVER`, `_WRITE_READ`, `_SET_TIMEOUT` | go: `kw_i2c_set_speed() recover() write_read() set_timeout()`; `struct kw_i2c_ioc_xfer` goes |
| `KW_SPI_IOC_SET_CONFIG`, `_GET_CONFIG`, `_TRANSFER` | go: the configuration comes with `kw_spi_transfer()`; `struct kw_spi_ioc_xfer` goes |
| `KW_FLASH_IOC_ERASE`, `_GET_ERASE_SIZE` | go: `kw_flash_erase()`, `kw_flash_geometry()`; `struct kw_flash_ioc_erase` goes |
| `KW_SPMI_IOC_COMMAND` | goes: `kw_spmi_command()`; `struct kw_spmi_ioc_cmd` goes |
| `KW_WDT_IOC_START STOP FEED SET_TIMEOUT GET_TIMEOUT GET_TIMELEFT GET_STATUS` | go: `kw_wdt_start() stop() feed() set_timeout() get_timeout() time_left() status()`; `kw_wdt_stop()` answers `KW_EPERM` with `KW_CFG_WDT_NOWAYOUT` (2.2) |
| `KW_MMC_IOC_WINDOW` | goes (it positioned the device file); `struct kw_mmc_ioc_window` goes |
| `KW_MMC_IOC_GET_INFO`, `_ERASE` | go: `kw_emmc_get_info()`, `kw_emmc_erase()`; `struct kw_mmc_ioc_erase` goes |
| `KW_MMC_IOC_GET_EXT_CSD` | function: `int kw_emmc_get_ext_csd(const struct kw_device *dev, void *buf);` 512 bytes; host lock, `emmc_enter()`, the CMD8 routine of attach |
| `KW_MMC_IOC_GET_STATUS` | function: `int kw_emmc_get_status(const struct kw_device *dev, uint32_t *status);` CMD13 under the host lock |

The four new functions lie in sections of their own and leave an image that neither calls nor exports them. `file_ro()`, which kept the whole-device
file of a flash or block device from writing over a read-only partition, goes with that file; `kw_part_write()` and `kw_part_erase()` still answer
`KW_EPERM`, and the whole-device calls `kw_flash_write()` / `kw_block_write()` were never guarded.

**What open and close of a device file did, and who does it now** (bus-class 3.1 to 3.12; a class that is not named had the default functions):

| Class | open / close | Now |
|---|---|---|
| every class | held the reference to the device while the file was open | `kw_dev_get()` / `kw_dev_put()` by a module that uses a device of a loadable driver (3.4) |
| serial | `kw_serial_start()` / `kw_serial_stop()`: the receiver and its interrupt were on only while the port had a user | gone, without a replacement (INT-07): a user that is killed would leave its count behind. The receive interrupt of a ready port is on exactly while the port has a receive ring or an installed callback (bus-class 4.3) |
| watchdog | start / stop (no stop with `KW_CFG_WDT_NOWAYOUT`) | `kw_wdt_start()`, `kw_wdt_stop()`; nothing stops a watchdog implicitly any more |
| mmc | positioned the file on an area (`KW_MMC_IOC_WINDOW` moved it) | the area is an argument of the `kw_emmc_*()` calls |

### 2.5 Binding a class without the table: not built

The fastest form that keeps drivers as separate files is a generated line `#define kw_wdt_feed xwdt_feed` for a class that one built-in driver serves.
Measured: 25 cycles against 28 for the whole call on M0 [T `thin.py`; research: 31 against 34], 4 cycles on M3 [C], two dependent loads and the indirect
branch on M7 (time unknown); 60 B per class, 8 B if the table must stay for modules [T research 3]. Binding the TABLE at build time
(`#define KW_DT_API_WATCHDOG (&xwdt_api)`) gains nothing without link-time optimisation: the literal load replaces the load of `dev->api`.
What the function form needs: every operation of every driver gets external linkage and a fixed name; one more generated header; every class function
in a second form behind `#ifndef`; the export step must hide that header; every class test runs twice. The order allows the binding only without
extra machinery in drivers, classes and build, and the gain is 1 % of the shortest real path (3 of about 130 cycles of a one-byte serial write), so
there is **one binding**, the table of the device. Consequences: nothing changes in a class when modules are enabled or when the devicetree marks a
device as waiting for a loadable driver; a derived board that adds a second driver for a class changes its devicetree only, and each device reaches
its own driver because the table hangs on the device (tested: section 14); no name that a module imports can mean two things.
Also not built: operations of a driver inlined into the caller (17 instead of 31 cycles for functions of a few instructions [T research]): it would
put driver code into a header.

## 3. Loadable modules

### 3.1 The call from a module into the firmware (replaces D1 and D2 of `modules-symbols.md`)

| Form | Extra cycles per call, M0 / M3 | RAM | Loader |
|---|---|---|---|
| D1 / D2: `BL` to a veneer with a slot | +18 [M] / +5 [C] | 8 B per import, + 12 B once on M0 | one primitive: add a value to a word |
| **literal of the caller and `BLX`** (`-mlong-calls`) | **+1 / +2** [T] | 4 B per function that calls the import | the same primitive, unchanged |
| `BL` patched in place | 0 / 0 [T] | 0, but a veneer per import must stay for sites out of reach | + 226 / 216 B, a second unit list, 73 cycles per site at load, reach 16 MB |

Nine real modules [T research 5.2]: import RAM 516 -> 324 B on M0, 376 -> 320 B on M3; files 618 -> 476 B on M0. End to end on kwemu with the
unchanged fix-up engine, module at 0x10000 and at 0x20004000: one call 36 -> 19 cycles.
**Decision: literals.** D1's reasons: "RISC-V needs instruction patching" stays true and RISC-V keeps the veneer of D2 until a compiler exists
(nothing was ever compiled for it); "helpers reached with `BL`" is true only for the M0 switch helpers, which keep a veneer; "calls between the files
of a module stay branches" costs +1 cycle with the option. Point 7 of the order (the loader connects the call itself where the distance allows, a
small bridge where not): with literals no bridge code exists at all; the call instruction jumps into the firmware function at any distance, and what
the loader writes is the caller's own literal. Patching the `BL` would save the last cycle only where the module lies within 16 MB, which the
temporary memory map does not give a module in data RAM (0x20000000 against 0x10000000), and wherever it does not reach it falls back to the 18-cycle
veneer. Not built. This departs from the wording of point 7; N1 is accepted and settles that point (13:25), so the module-call half of the work (TL3b, section 12) goes ahead.

What changes:
- **Compile arguments of a module, Arm:** `-mlong-calls -mword-relocations` (was `-mword-relocations`). Result on M0 and M3: `ldr r3,[pc,#n]; blx r3`
  and one `R_ARM_ABS32` word [T].
- **No `-fno-optimize-sibling-calls`** (IP-1 replaces INT-05, which had added it). Nothing looks at a return address any more (3.4 item 3), so a module keeps its tail calls, which save 4 B and about 6 cycles each on ARMv7-M.
- **`kwmod.py stubs`** (`cmd_stubs`, `stub_text`). Today an import that is used but is no branch target gets a slot word
  (`NAME: __kwi_NAME: .word key`), which is linked into the image before `pack` runs; with `-mlong-calls` alone every import would keep that
  word besides its literals [T check/e10: 8 B per import, not 4]. New rule: such an import gets no word. `stubs` defines `NAME` as the absolute
  value 0 and hands the key over in an absolute symbol `__kwk_NAME = key`. A veneer with its slot (`__kwi_NAME`, as today) remains for an import
  that is the target of a branch relocation: hand-written assembly, and `__gnu_thumb1_case_*` when the firmware exports them (they reach their
  table through LR, which the veneer keeps). An import that an object names through `__kwi_NAME` (`KW_IMPORTED()`, `KW_IMPORT_DATA()`) keeps its slot word,
  because the code reads it (13:25). With the option no C call is one, so the generated file normally holds no code.
- **`kwmod.py pack`** (`cmd_pack`, `relocate`). It accepts an `R_ARM_ABS32` against a name that has a `__kwk_` symbol (today: "reference to
  something outside the module"; an absolute or undefined symbol without one is still refused). Per import: the first such word with addend 0
  becomes the slot (it receives the key; unit with flag 1), every other word is a unit with flag 0 and keeps its addend. An import that has a
  veneer uses the veneer's slot, and its literals are units with flag 0. An import whose words all carry an addend (imported data,
  `&table[1]`) gets a slot word appended to the text part, as every import has today. Saves 4 B per import; a file packed the old way still
  loads. Tests (`tests/tools`, kwmod): one literal; two literals in two functions; veneer and literal for one name; only words with an addend;
  an absolute symbol without key.
- **`.kwm` format 2:** unchanged, also its `abi` byte: units mean what they meant. **Loader** (not implemented yet): nothing differs from
  `modules-symbols.md` 4.4; the veneer text of 3.8 stays for the cases above.
- On M3 / M4 code fetched from 0x20000000 up is slower as a whole (M4 TRM 2.3.1); where a module is placed matters more than its imports (N2).

### 3.2 What a module calls and what it may have inline

- **Calls:** every exported function by its name, through its literal.
- **Inline, from the SDK headers,** only if the body depends on nothing that a key does not cover: (1) compositions of exported
  calls: `kw_dev_find()`, `kw_dev_get()` and `kw_dev_put()` (3.4 item 3), `kw_clk_enable()` (NULL test, then `kw_clkdev_enable()`), `kw_spi_write_then_read()`, `kw_drv_mutex_lock()`, `kw_drv_spin_lock()`;
  (2) arithmetic on public structures and constants (`KW_FIELD_*`, `kw_i2c_msg_timeout_us()`, `kw_spmi_wire_cmd()`) and register access `kw_reg_*`.
- **Never inline in a module:** anything that reads `dev->api` (2.2) or the state of a device, and the firmware's own fast paths (the one-core spinlock,
  `kw_thread_self()`, atomics): a module file must fit any number of cores and any lock backend of its CPU kind.
- **`kw_dev_is_ready() _state() _error()` are real functions for a module (IP-2):** `KW_THIN` prototypes with the body under `#ifndef KW_MODULE_BUILD`, and
  `KW_EXPORT_THIN(device, ...)` lines in `kw_device.c`. Compiled into the program they read `dev->state`, kernel RAM: an isolated program that called one was killed,
  although the same file runs unisolated. So no layout is compiled in and the token `kw_dev_abi` goes, with `KW_MODULE_NEEDS()`; as a data export it
  could be neither gate nor pure, and every isolated program that included `kw/device.h` would have been refused. Price: the test of driver rule 6 in a LOADABLE driver is a call
  (about + 9 cycles on M0 [E]); three real copies, 26 B + 24 B of table on M0 [compiled for IP-2]. Built-in code: unchanged.
- **The check that refuses a module built against another interface** stays as it is: every import carries the key of its declaration (4.4). The
  export step takes the declarations in the module's view (`-DKW_MODULE_BUILD=1`), so nothing that the firmware inlines for itself enters a key.

### 3.3 A driver in a module

It registers with `kw_<class>_driver_register()` (key `uses=kw_driver,kw_<class>_ops,<class part>`; the class part is the structure a driver embeds as the
first member of its data: `kw_serial_port`, `kw_i2c_bus`, `kw_spi_bus`, `kw_spmi_bus` (13:25), `kw_dma_ctlr`, `kw_mmc_host`, as bus-class 3.14 has it. Without it a
serial driver module built for another ring size has the same key [T check/e9], and its own members would lie over the rings and semaphores
of the firmware; the compatible id does not cover it). The driver core hangs its table on the device. Callers reach
it with the same two loads and one jump as a built-in driver: 0 extra cycles [M: 529 = 529]. Its own calls into the firmware
(`kw_serial_rx_service()` in its handler, `kw_drv_wake()`) cost +1 each instead of +18: received byte to reader 1,683 -> the same as built in, + 2.
The paths above and below the jump are the same code for both; a class has nothing to switch.

### 3.4 What keeps a module loaded while a call is inside it (paid at the start and the end of a use, never per call)

1. **Driver of a class with a core lock** (serial, I2C, SPI, SPMI, mmc, dma): the core enters the driver only under its lock and after the state test
   under that lock. Unbind sets `KW_DEV_STOPPING`, then `remove()` takes the same lock (driver rule 6): when it returns, no thread is inside and none
   can enter. Nothing per call, nothing for the user to do.
2. **Driver of a one-jump class** (clock, timer, watchdog, flash, block): the user takes a reference, `kw_dev_get(dev)` before its first call and
   `kw_dev_put(dev)` after its last (68 and 62 cycles [M], twice in the life of the user). `kw_driver_unregister_range()` answers `KW_EBUSY` while one
   exists. A built-in consumer that the devicetree names (a field of type `dev`) needs none: the core refuses to unbind a provider that a bound
   device needs. The partition layer and a mounted file system need none either: the generator refuses partitions on a storage device whose driver is loadable (dt-driver-model 4.1.3; INT-09).
3. **A reference of a module that dies or forgets it.** An open file used to hold the reference and the POSIX purge released it; without files
   the driver core keeps the list itself (with `KW_CFG_MODULES`, also when no driver is loadable: a killed program must not leave a count behind
   that ends in `KW_EBUSY` for everybody). The owner of a reference is the module that contains the CALL, not the calling thread: `init()` and
   `exit()` of a module run in the loader's thread, callbacks in firmware threads, and `kw_dev_get()` is allowed in a handler [TLC-05].
   **The module passes an address of its own; nothing is deduced from the return address (IP-1).** On ARMv7-M GCC ends a function whose last statement is
   an imported call with `bx r3` [compiled with the module arguments], so the return address is that of the CALLER of the module: the firmware, for `init()`, `exit()`, `main()` and every
   callback; on Cortex-M0 it is right, so the emulator tests of that CPU cannot show it. Modules without sibling calls (INT-05) are not enough: a FIRMWARE function that ends in `kw_dev_put()` for its
   caller, as `kw_dma_release()` does, becomes `b.w kw_dev_put` on Cortex-M3 [compiled], with the return address of the module that called it; the put finds no hold and the reference stays for ever. `scripts/kwmod.ld` defines `__kwm_self` as image word 0, and `kw/device.h` has in a module build:

```c
extern const char __kwm_self[];         /* scripts/kwmod.ld: start of the image of this module */
int  kw_dev_get_from(const struct kw_device *dev, const void *self);
void kw_dev_put_from(const struct kw_device *dev, const void *self);
static inline __attribute__((always_inline)) int kw_dev_get(const struct kw_device *dev) { return kw_dev_get_from(dev, __kwm_self); }
static inline __attribute__((always_inline)) void kw_dev_put(const struct kw_device *dev) { kw_dev_put_from(dev, __kwm_self); }
```

   A module source writes `kw_dev_get(dev)` as before; it costs 4 B and 2 cycles more per call site, and a tail call no longer matters. The firmware's own
   `kw_dev_get()` / `kw_dev_put()` only count (no compare with the image, no noinline) and are not exported. `kw_dev_get_from()`: `base = kw_mod_base(self)`; NULL: `KW_EINVAL`; else
   the reference is noted as `{dev, base}` in `kw_dev_holds[8]` under the driver core's spinlock
   (`KW_ENOMEM` when full). `kw_dev_put_from()` clears one entry with that device and that base and drops the reference; without such
   an entry it changes nothing, so a module cannot drop a reference that it does not hold. A get of firmware code is never noted, also one that
   a class core takes for its caller (`kw_dma_request()`, `kw_i2c_target_register()`): the firmware function that took it gives it back (item 4).
   The unload protocol calls `uint32_t kw_dev_purge(uintptr_t lo, uintptr_t hi)` in step 6, when no thread of the range is left: it drops every
   reference whose entry has its base in the range (never below 0 references) and returns their number. About 220 B and 64 B of RAM [E]. Needed from the loader:
   `kw_mod_base()` answers in every context (it takes the registry spinlock, MS 4.4) and for an entry in every state from before `init()` to the
   free of the block.
4. **Callbacks into a module** (serial receive callback, DMA `done`, timer alarm, I2C target) are cancelled by range, as kernel timers, work items
   and shell commands already are in SH 16 step 4. No class function pins a module: a killed program never gives a pin back and would stay loaded
   for ever (`kw_mod_reap()` skips it), and a one-shot alarm has no call that removes it [TLC-15]. The driver core gets
   `uint32_t kw_dev_cb_purge(uintptr_t lo, uintptr_t hi)`, called in step 4 behind `kw_driver_unregister_range()`. It calls the purge of every
   class in the image, each call inside the `#if` of its option (13:25), and returns the number of callbacks it cancelled; a number other than 0 counts as "alive" in step 5.
   - `kw_serial_purge()`: a receive callback in the range is removed as `kw_serial_set_rx_callback(dev, NULL, NULL)` removes it.
   - `kw_i2c_target_purge()`: a target whose callback or argument lies in the range: `kw_i2c_target_unregister()`, which also gives back the
     reference that the core took for it.
   - `kw_dma_purge()`: a channel whose callback or argument lies in the range is stopped and released, with its reference (dma.md 4,
     invariant 6: `remove()` never meets a claimed channel).
   - Timer (a class without core; the driver keeps the callback): for a module the names `kw_hwtimer_set_alarm()` and `_set_periodic()` are
     exported as two functions of `drivers/timer/timer_mod.c` (`KW_EXPORT_AS`, the same prototypes; the file exists only with `KW_CFG_MODULES`).
     They are `kw_timer_mod_set_alarm()` and `kw_timer_mod_set_periodic()`. They require a hold on the device by the module that contains the callback `cb` (`KW_EPERM` without one; IP-1)
     and set the alarm mark of that hold (bit 0 of `base`), both through `int kw_dev_hold_mark(const struct kw_device *dev, const void *caller)` of
     `drivers/core/kw_core.h` (`caller`: any address inside the module, here `cb`; `KW_OK`; `KW_ENOENT` without a hold; any context; 13:25), and make the table call. The purge calls `cancel_alarm()` for every marked hold of the range. `kw_dev_put()` drops the reference of a marked entry
     but keeps the entry until the purge; the next `kw_dev_get()` of the same module on that device uses it again. Built-in code keeps the
     one-jump form and pays nothing. The alarm of a timer device has one user.
   Each class purge walks the devices of its class (`kw_devices[i]` with `kw_dev_class[i]` equal to the class: a generated `const uint8_t` per device,
   13:25) and reads the class part under the class lock: 40 to 60 B per class, only with
   `KW_CFG_MODULES` [E]. `kw_mod_ref()` keeps the uses that modules-symbols gives it.
5. **Files of a module.** A module may keep a `kw_file_t` or `kw_dir_t` in its own memory, and littlefs links every open object into a list. After
   the block is freed, the next file call of anybody follows that list into reused memory [T check/e6: SIGSEGV inside littlefs]. So the wrapper
   links its open objects itself (4 B per object, under `fs->lock`) and gets `uint32_t kw_fs_purge(uintptr_t lo, uintptr_t hi)`: for every
   mounted file system it closes each file and directory object that lies in the range, as `kw_fs_close()` and `kw_fs_closedir()` do, and returns
   their number. Step 6 calls it before the block is freed. A module reaches the file system with `kw_fs_t *kw_fs_root(void)` (the one that the
   code which mounts named with `kw_fs_set_root()`, the only call that names it, also for POSIX (13:25); NULL: none). Mount, unmount and format are not exported, so no `kw_fs_t` lies in a module
   (R-FS-3 in section 5). The files of the POSIX layer lie in the firmware and are closed by `kw_posix_purge()`.

### 3.5 A program without POSIX

Its imports are the literals of the functions it calls; nothing else enters its file (the measuring program had 40 veneers = 332 B; the same
imports as literals are about 200 B [E]). The SDK headers `kw/kw.h`, `kw/device.h` and `kw/drivers/*.h` include nothing of `lib/posix/include`. In
an image with `KW_CFG_POSIX=0` no POSIX code exists and `exit` is the line `KW_EXPORT_AS(module, exit, kw_mod_exit)` of the loader. In an image
with POSIX the layer is there for the programs that want it; a program that imports none of its names pays only its process slot (8 B, with `threads_made`: 13:25).

## 4. Exported symbols

When programs and drivers call kernel and class functions directly, the exported set is the public interface of a firmware.

### 4.1 What is exported: groups by purpose

| Group | Contents | Owner |
|---|---|---|
| `kernel` | threads, semaphores, mutexes, events, conditions, timers, time, notifications (`kw_thread_notify()`, `_notify_wait()` were missing), the spinlock and interrupt-lock functions, the three atomic functions | arch-locks |
| `ipc` | queues, message queues, pipes, pools, heap | arch-locks |
| `libc`, `libgcc` | `mem*`, `str*`; compiler helpers (`nodecl`, whole libgcc members) | tree-build |
| `libgcc64`, `libgcc64s` (13:25) | the unsigned and the signed 64-bit division; never part of `ALL`, an image adds them by name (`EXPORTS ALL libgcc64`) | tree-build |
| `device` | `kw_dev_find_class()` (`kw_dev_find()` is inline over it), `kw_dev_get_from()`, `kw_dev_put_from()` (IP-1), `kw_dev_state() _is_ready() _error()` (IP-2) | dt-driver-model |
| `device_drv` | `kw_driver_register() _unregister()`, `kw_drv_wait*()`, `kw_drv_wake()`, `kw_drv_can_block()`, `kw_drv_sleep()`, `kw_reg_poll*()`, `kw_reg_*_rep*()`, `kw_arch_busy_wait()` (13:25), `kw_dma_map()` and its three companions | dt-driver-model |
| `<class>` (12) | the consumer functions of the class core and its one-jump functions; an optional function inside the `#if` of its option (`kw_emmc_erase()`, `kw_emmc_write_reliable()` in `mmc`: 13:25) | the class's area |
| `<class>_drv` (12) | what a driver of the class calls: `kw_<class>_driver_register()`, `kw_serial_port_init()`, `kw_serial_rx_service()`, `kw_dma_complete()` ... | the class's area |
| `storage`, `fs`, `shell`, `module` | `kw_part_*`; `kw_fs_root()` and the file and directory calls of `kw_fs_*` (not mount, unmount, format: 3.4 item 5); `kw_shell_register()` ...; `kw_mod_ref()`, `kw_mod_list()`, `kw_mod_free_bytes()`, and `exit` in an image without POSIX (IP-6: below) | bus-class, file system, shell, modules-symbols |
| `boot`, `diag` | `kw_boot_info()`, `kw_update_result()`, `kw_update_slot()`, `kw_update_confirm()` (were `boot.exp`; the writer of an update is not exported: a killed module would leave it open; OP-17); the functions of `diag.exp`, each line inside the `#if` of its option (was `EXPORTS_IF`) | boot-firmware, systems |
| `posix` | the standard names, aliases of the `kw_posix_*` functions | posix-isolation |
| `app` (13:25) | functions of a firmware application for its own modules (`samples/modhost`); the enumerator is `KW_XG_app`, as `KW_XG_##group` forms it | the application |

- **A group is in an image exactly when its code is.** The line stands beside the function, inside the same `#if`. A derived board without a watchdog
  compiles no `watchdog_core.c` and has no group `watchdog`; one that switches `KW_CFG_POSIX_TIER2` off has no `fsync`. No file is edited for it.
- **No thread of a module is ever inside the loader (IP-6).** `kw_mod_init`, `kw_mod_load_begin / _write / _end`, `kw_mod_load`, `kw_mod_unload`, `kw_mod_wait`, `kw_mod_reap`, `kw_mod_base`,
  `kw_fs_load_module(s)` and `kw_mod_shell_init` have no export line. Such a thread holds no mutex there, so the unload of its own program (or a fault of it under isolation) would abort it, and the
  other module's name and memory would be lost until reboot (modules-symbols 4.5 item 6). An application that lets a program start others exports a function
  of its own in group `app` that hands the load to a thread of the firmware.
- **Never exported:** a function of a driver (the tool refuses a line in a source that a binding lists) and the firmware's inline forms.
- **How an image chooses:** `kw_add_image(<name> ... EXPORTS ALL | <group>... [EXPORTS_FOR <module>...])`.
  `ALL`: an image that must take unknown modules later; every group it has but `libgcc64` and `libgcc64s`, which are named beside it (13:25). Cost [M]: 8 B per name and the functions that only modules use (169 names:
  1,352 B + 9,668 B). A list: those groups only; a group of the list that this image does not have is a note, not an error (the derivative that lost
  the class); a word that is no group is an error. `EXPORTS_FOR m1 m2`: an image whose modules are all known: the table holds exactly the keys that
  these module files import, the SDK still lists every key (the modules are built from the keys and the table from the modules: two commands, 4.2), and a function that none of them needs is
  not referenced by the table, so `--gc-sections` removes it. A module outside the list fails to load with `KW_ENOSYM`. With isolation on the gate tables are made for the same choice (9; IP-5).
- The automatic class manifests (R-TB-2) and `EXPORTS_IF` (CR-TB-2) are void: `ALL` and the `#if` around a line do their work.

### 4.2 The line beside the function, and the tools

```c
/* include/kw/kw_export.h, added */
enum {                                  /* the groups; the comment is the owner that the report prints */
    KW_XG_kernel = 1,                   /* arch-locks */
    KW_XG_ipc,                          /* arch-locks */
    /* ... one line per group of 4.1 ... */
};
#ifdef KW_EXPORT_SCAN                   /* set by the export step when it preprocesses the sources of an image */
#define KW_EXPORT(group, sym)                   __kw_export__ __FILE__ __LINE__ #group " " #sym ;
#define KW_EXPORT_AS(group, name, sym)          __kw_export__ __FILE__ __LINE__ #group " " #name " = " #sym ;
#define KW_EXPORT_ATTR(group, name, sym, attr)  __kw_export__ __FILE__ __LINE__ #group " " #name " = " #sym " " attr ;
#define KW_EXPORT_THIN(group, sym)              __kw_export__ __FILE__ __LINE__ #group " " #sym ;
#define KW_EXPORT_HEADER(group, file)           __kw_export__ __FILE__ __LINE__ #group " include " file ;
#define KW_EXPORT_RULE(group, text)             __kw_export__ __FILE__ __LINE__ #group " " text ;
#else                                   /* every normal compile: 0 bytes */
#define KW_EXPORT(group, sym)                   _Static_assert(sizeof(&sym) != 0 && KW_XG_##group != 0, "export")
#define KW_EXPORT_AS(group, name, sym)          KW_EXPORT(group, sym)
#define KW_EXPORT_ATTR(group, name, sym, attr)  _Static_assert(KW_XG_##group != 0, "export")
#define KW_EXPORT_THIN(group, sym)              extern inline __typeof__(sym) sym; KW_EXPORT(group, sym)
#define KW_EXPORT_HEADER(group, file)           _Static_assert(KW_XG_##group != 0, "export")
#define KW_EXPORT_RULE(group, text)             _Static_assert(KW_XG_##group != 0, "export")
#endif

/* kernel/kw_sync.c */
KW_EXPORT_HEADER(kernel, "kw/kw.h");
int kw_sem_give(kw_sem_t *s) { ... }
KW_EXPORT(kernel, kw_sem_give);

/* lib/posix/kw_posix_fd.c */
KW_EXPORT_HEADER(posix, "unistd.h");
KW_EXPORT_RULE(posix, "const KW_O_RDONLY KW_O_WRONLY KW_O_RDWR");
kw_ssize_t kw_posix_write(int fd, const void *buf, size_t len) { ... }
KW_EXPORT_AS(posix, write, kw_posix_write);     /* the same address under the standard name: 8 B, 0 cycles */
```

`KW_EXPORT_ATTR` carries the attributes of a manifest line (`data`, `nodecl`, `v=N`, `uses=T`); `KW_EXPORT_RULE` its directives (`const`, `opaque`,
`nofollow`). Functions in assembly and compiler helpers get their lines in a C file of their component
(`KW_EXPORT_ATTR(libgcc, __aeabi_uidiv, __aeabi_uidiv, "nodecl");`).

**Two commands, so that the build graph has no cycle.** The modules of `EXPORTS_FOR` are compiled against `sdk/exports.keys`, and the restricted
table is made from those modules: one command for both is a circular dependency [T check/e7: CMake drops it with Makefiles, Ninja stops].

**`kwmod.py exports --sources <list of the C sources of the set> ...`** (the other arguments as today; it does not know what the image chooses):
1. Every listed source that contains the text `KW_EXPORT` is preprocessed with the compile line of the image plus
   `-E -P -DKW_EXPORT_SCAN=1 -MD -MF <file>.d` (9 ms per file [T: 20 runs 0.18 s]); the markers become manifest lines per group. A marker carries
   `__FILE__` and `__LINE__` of the place where its line stands, also when that is a header [T `exp/mark`]: so the tool can refuse a line in a header or in a
   driver's source and can write the place into `exports.json` (with `-P` alone, two sources that include one header give the same output
   [T check/e8]). The line grammar of `modules-symbols.md` 3.5 remains the tool's internal form, so its parser, checks and key code stay as
   implemented. The `*.exp` files go.
2. The probe (its 4.1.2) includes the headers of the `KW_EXPORT_HEADER` lines and is compiled with `-DKW_MODULE_BUILD=1`.
3. It writes `sdk/exports.keys`, `sdk/exports.abi` and `exports.json` (every export that the image has, whatever it chooses) and one depfile.
   The command depends on the listed sources, on the probe's depfile (public headers, as today) and on the depfiles of the scan: every header
   that decides an `#if` around a line, private ones included (`kw_internal.h`, the generated devicetree header). Without them a changed option
   test in a private header would leave a stale table.

**`kwmod.py table --json exports.json --groups ALL|g1,g2 [--for a.kwm,b.kwm] -o kw_exports.c`** (new, `cmd_table`): the table of the image,
restricted to the groups and, with `--for`, to the keys that the named module files import. It depends on `exports.json` and on those files.
`kw_add_module()` depends on `sdk/exports.keys` (first command); the image links `kw_exports.c` (second command) and nothing else of the two.

**This answers D9** ("exports of a component this image does not link give undefined references"): only the sources of the image's own set are read,
with its own options, so a line that the image does not compile does not exist. [T `exp/scan.py`: with the option of a function off, its line is
absent; with GCC for Cortex-M0 and with the host compiler.]

**What refuses a mistake.** The compiler, in every build, also on the host: a group that does not exist, a name that is not declared [T]. `kwmod.py
exports`: a name exported twice in the image; an alias whose prototype differs (the generated `_Static_assert`); a line in a driver's source or in a
header; a name whose declaration the probe does not find in the module's view; a group word that the enum does not have. The linker: a one-jump
function exported without `KW_EXPORT_THIN` (no real function exists). The key-file gate of D10 for a product, unchanged. `kwcheck.py sources --rule
export-place`: the line stands at file scope directly behind its function, or in the block at the end of a class core.

### 4.3 Names under the one binding

A name that a module imports is always a real function of the kernel or of a class core: a core function, or the real copy of a one-jump function
(`KW_EXPORT_THIN`). It means the same on every board, with one driver or several, with the driver built in or loaded. A module build sees prototypes
only, so no inline body of a class can carry a table layout or a binding into a module.

### 4.4 Versions: what refuses an old module

| Change in the firmware | Old module |
|---|---|
| body of a function; a new export; an export removed that it does not import; an option that changes no declaration it uses; number of cores, lock backend; an operation appended to a class table or `struct kw_driver` changed, for a module that only USES the class | loads |
| parameter or result of a function; size or members of a public structure it passes; a constant named by a `const` rule (`KW_CFG_TICK_HZ`); `v=N` raised because the meaning changed | refused: the modules that import that name, no other |
| `struct kw_device` | refused: every module that imports a function with a device parameter; the key of such a function contains the structure (IP-2) |
| `struct kw_devstate` | loads: no module compiles it in (IP-2) |
| a class table, or `struct kw_driver` | refused: the driver modules of that class (`kw_<class>_driver_register ... uses=kw_driver,kw_<class>_ops,<class part>`); no program |
| the class part that a driver embeds in its data (`struct kw_serial_port` with another ring size, `kw_i2c_bus`, `kw_spi_bus`, `kw_spmi_bus`, `kw_dma_ctlr` with another `KW_CFG_DMA_CHANNELS`, for which no `const` rule exists (13:25), `kw_mmc_host`) | refused: the driver modules of that class, by the same key (3.3). Test: a serial driver module built with `KW_CFG_SERIAL_RX_RING=0` does not load into a firmware with ring 64 |
| CPU kind | refused (byte of the file header) |

Keys are as in `modules-symbols.md` 4.1 (`id32(NAME "\0" tag) | 1`), with the declarations taken in the module's view. So thin calls bind a module to
less than before: programs no longer depend on any class table. Test to add: the key files of `emu_m0` (two cores) and of its derivative `emu_m0_s`
(one core, inline locks in the firmware) are equal in every common name.

### 4.5 What the chip keeps, and the list for a release

- In the image: `kw_export_table[]`, 8 B per export (key, address), sorted by key, and a count; no names. In RAM: nothing. In a module: 4 B per
  literal. `kw_export_find()` is a binary search, 159 cycles per import [M], 2 % of the load time, and runs at load only; a call costs nothing.
- `exports.json`: per export its name, target, group, owner, source file and line, key, `v`, kind. `kwsize.py exports <image>.elf --exports
  exports.json [--md] [-o FILE]` prints per group the names, the table bytes, the bytes of the functions (`nm -S`) and the bytes kept ONLY for
  modules; for the last it links the image a second time with an empty table and compares the symbols (exact; a few seconds, so only in the targets
  `export-report`, `size-report` and `doc-sizes`, which writes `doc/generated/exports.md`).

## 5. POSIX: descriptors for files and the console only

```c
/* lib/posix/kw_posix_fd.c; replaces kw_px_tab[], px_con, kw_px_get(), kw_px_put(), kw_px_final() */
struct kw_px_file {                 /* descriptor 3 + i is px_files[i]: no table besides the file objects */
    kw_file_t f;                    /* its flag `open`, read under the file system's mutex, is the truth */
    uint8_t owner;                  /* process slot of the opener, 0 = firmware; KW_PX_FREE (0xFF): free; kw_posix_init() writes that into
                                     * every slot (zeroed storage would mean "owned by the firmware"). Written under kw_px_lock */
    uint8_t busy;                   /* 1 from open() to close(): the number is taken */
};
static struct kw_px_file px_files[KW_CFG_POSIX_FILES];
static const struct kw_device *px_con;      /* the console of 0, 1, 2; NULL: the null device */
```

**Every `read()`, `write()`, `lseek()` on a file:** `i = fd - 3`; `i >= KW_CFG_POSIX_FILES` or `px_files[i].owner != kw_thread_self()->px_proc`:
`EBADF`; else `kw_fs_read(&px_files[i].f, buf, len)` and the result or `errno`. Two compares, no lock, no count: 67 cycles of POSIX code in the
model [T] against 263 [M]. The one lock of the call is the file system's mutex (before: two spinlock round trips, the mutex and two calls through
pointers for it); on two cores with the software lock that is about 380 cycles less [E]. A wrong access mode is refused by littlefs (`KW_EPERM`,
reported as `EBADF`) on the error path.

**Needed from the file-system wrapper (`subsys/fs/kw_fs.c`). R-FS-2:** it takes `fs->lock` itself instead of giving littlefs lock callbacks;
`kw_file_t` gets `uint8_t open` (set by `kw_fs_open()`, cleared by `kw_fs_close()`, both under the mutex); `kw_fs_open()` stores `f->fs` before
it takes the mutex and nothing clears it afterwards; every file call answers `KW_EINVAL` for `f->fs == NULL` before the mutex (an object that was
never opened names no file system whose mutex could be taken [TLC-08]) and, under the mutex, for a file that is not open. **R-FS-3:** the list
of open objects, `kw_fs_purge()`, `kw_fs_root()` and `kw_fs_set_root()` of 3.4 item 5. Then:

- **`close()` while another thread is in `read()`:** the reader holds the mutex; `kw_fs_close()` waits for it and closes; a reader that comes later
  gets `EBADF`. The reference count existed for a read that blocks in a device for ever; a littlefs call waits for the medium only.
- **Several threads on one descriptor:** one after the other, position shared, as POSIX has it.
- **A number given out again while a thread is still inside:** only a process with several threads can do that to itself. Those are a program
  that called `pthread_create()` and process 0, which holds every firmware thread and every thread made with the native `kw_thread_create()`,
  also by a program (PX D7). A slot goes back to the common pool at `close()` only if its process is a program that never called
  `pthread_create()`. A slot of a program with threads stays with that program, which uses it again itself, until the program ends; a slot of
  process 0 stays with process 0 for good [TLC-07: otherwise a thread of process 0 that has passed the owner test writes into the file that
  another program opened under the number meanwhile]. So no thread can ever reach a file that ANOTHER process opened under the same number,
  which is the leak that would count under isolation. Cost: `KW_CFG_POSIX_FILES` must be the largest number of files that process 0 ever has
  open at one time plus those of the programs. Inside one process a `close()` beside a `read()` of the same number is the race that POSIX leaves
  to the process.
- **`open()`:** under `kw_px_lock` a slot that is free, or the caller's own and not busy: `owner = me, busy = 1`; then `kw_fs_open()`; on failure
  the slot is given back. No free slot: `ENFILE`, because the pool is one for the system (13:25). A thread killed between the two leaves a slot that the purge closes (`kw_fs_close()` answers `KW_EINVAL`: before the mutex
  for a slot that was never opened, `f.fs == NULL`, under it for one that is not open); inside `kw_fs_open()` it holds the mutex and `kw_thread_scan_range()` does not abort it. The mutexes on the stack of `open()` and of the
  last close go.
- **Unload, kill, exit:** `kw_posix_purge(lo, hi)` counts the threads of the program (`kw_thread_scan_range(lo, hi, 0)` and its pool threads).
  While one lives it closes nothing and returns their number plus the busy slots; the unload loop aborts them, and one that is inside a file call
  finishes it first because it holds the mutex. With none left it calls `kw_fs_close()` on every slot of the process, frees slots, synchronisation
  objects and directories, and returns 0. `exit()` in the main thread of a program closes its files itself, also while threads of `pthread_create()` still live (IP-10): the
  file system commits a file at its close, and who releases the block may come much later.

**Console.** `kw_posix_init()` sets `px_con` to `KW_DT_CONSOLE` if the devicetree has one, and does nothing else for it: a port with a receive ring receives from its probe on (INT-07; before, a start call was
needed, without which `read(0)` waited for ever [TLC-10]). `int kw_posix_console(dev)` changes the console: `if (dev != NULL && !kw_dev_is_ready(dev)) return KW_ENODEV; px_con = dev; return KW_OK;`. `dev == NULL`: the null device.
The console of a board may be a device that waits for a loadable driver, whose driver may also go and come again (IP-4): `px_con` stays set, `write()` returns its length and `read()` is `ENODEV` while no driver is there,
and the first probe of the driver switches the receiver on again; nothing of this layer has to run (test P28 of `posix-isolation.md` 6.1).
`write(1 or 2)`: `px_con == NULL`: result `len` (one load and test). Else the buffer is cut at every line feed:
`kw_serial_write(dev, piece, n)`, then `kw_serial_write(dev, "\r\n", 2)`; the scan is about 6 cycles per byte and a line costs one more serial
write of about 140 cycles, which holds no mutex on its fast path. `KW_ENODEV` (console suspended or failed): result `len`; another error: -1 and
`errno`. `read(0)`: `kw_serial_read(dev, buf, len, KW_FOREVER)`, CR becomes LF in the result. `close(0..2)` 0, `lseek` `ESPIPE`, `fsync` `EINVAL` with a console
and on the null device (13:25), `isatty` `px_con != NULL`. No entry and no state besides the pointer (4 B of RAM); nothing of the port is switched, so nothing is left behind (INT-07).

**What else changes in the layer.** `kw_posix_mount()` goes: paths are files of `kw_fs_root()` (13:25). `struct kw_px_proc` gets `uint8_t threads_made` (set by the first
`pthread_create()` of the program; it decides at `close()` whether a slot goes back to the pool), and other sources of the layer reach a slot with
`struct kw_px_file *kw_px_file_at(int fd)` (13:25). errno of a thread is `int px_errno` in the thread object; only with `KW_CFG_USERSPACE=1` there is a second word
`uintptr_t px_uerr`, the address of the user's errno; no union, no cast (13:25). `ioctl()` and `fcntl()` go; `KW_O_NONBLOCK` goes (a file does not block; console input with a time-out is
`kw_serial_read()`); `open()` takes paths of the file system only. The 32-byte buffer of `printf()` is not cleared (the `memset()` was 327 of
3,158 cycles), and the formatter fills a buffer instead of calling a function per character:

```c
struct kw_fmt_out {                             /* include/kw/fmt.h */
    char    *buf;                               /* characters go to buf[len++] */
    uint16_t len, cap;                          /* snprintf() with a size above 65,535 sets cap to 65,535: the rest is counted, not stored */
    int    (*flush)(struct kw_fmt_out *o);      /* called when buf is full and once at the end; empties it. NULL: characters
                                                 * beyond cap are counted and not stored (snprintf) */
    void    *ctx;
};
int kw_vfmt(struct kw_fmt_out *o, const char *fmt, va_list ap);     /* returns the number of characters, as before */
```

Sizes [E]: tier 1 without files about 3,190 -> about 2,400 B (table, get / put / final, device branch, ioctl, device seek and the two mutexes go;
get and put alone 144 -> 68 B [T research]); RAM -144 B (table 128, console entry 16), +2 B per file object of the layer and up to 8 B per `kw_file_t` of the wrapper (flag and list link). `KW_CFG_POSIX_OPEN_MAX` goes.

## 6. Class cores

| Operation | Checks | Lock round trips | Jumps into the driver | Before |
|---|---|---|---|---|
| `kw_serial_write()`, up to 16 B | length; ready, under the lock | 1 spinlock | 1 | mutex, "may I block", and per BYTE a spinlock, a state test, a jump |
| `kw_serial_write_atomic()` (built-in code only; OP-07) | may the caller block; then as above | 1 mutex + 1 spinlock per 16 B | 1 per 16 B | - |
| `kw_serial_read()`, up to 16 B waiting | length; ready, callback, under the lock | 1 spinlock | 1 | 1 spinlock, 16 jumps, 947 cycles masked |
| `kw_spi_transfer()`, `kw_i2c_transfer()`, `kw_spmi_read()` | arguments; ready before and under the lock | 1 mutex | 1 | the same; SPI NOR took the bus mutex twice |
| `kw_spi_transfer_held()` under the caller's `kw_spi_lock()` | arguments; owner of the lock (ready was tested by `kw_spi_lock()`: INT) | 0 (the caller's, once per sequence) | 1 | - |
| `kw_wdt_feed()`, `kw_flash_read()`, `kw_clkdev_enable()` | none in the layer (driver rule 6) | 0 in the layer | 1 | 0 |
| `kw_part_read()` | window; class of the device | 0 in the layer | 1 | 2 (storage table and glue, then the device) |
| `kw_emmc_read()` | arguments; ready before and under the lock; card state, range | 1 mutex | 1 per command | the same |
| `kw_dma_start()` | arguments; ready, under the lock | 1 spinlock | 1 | the same |

### 6.1 Serial

```c
struct kw_serial_ops {              /* mandatory-ops 3 */
    /* Put bytes into the transmit FIFO while it has room; returns how many (0: no room). Never waits. Port lock held. */
    uint32_t (*fifo_fill)(const struct kw_device *dev, const uint8_t *buf, uint32_t len);
    /* Take bytes out of the receive FIFO until it is empty, len is reached, or a byte came with a KW_UART_RX_* flag: that byte
     * is the last one stored and *status holds its flags (else 0). Returns how many. Port lock held. */
    uint32_t (*fifo_read)(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status);
    int  (*configure)(const struct kw_device *dev, const struct kw_uart_config *cfg);
    void (*rx_irq)(const struct kw_device *dev, int on);        /* optional, all three or none */
    void (*tx_irq)(const struct kw_device *dev, int on);
    int  (*tx_idle)(const struct kw_device *dev);
};
#define KW_SERIAL_BURST 16u         /* bytes per lock hold (was 32): the masked stretch */
```

`poll_in` and `poll_out` are the two bulk operations with a length of 1. `kw_console_write()` sends bursts, `fifo_fill` with up to 16 bytes per
lock hold; only the fault output calls `fifo_fill(dev, &c, 1)`. `kw_serial_write(dev, buf, len)`:

```
if (len == 0) return 0                                      /* len > 0x7FFFFFFF: KW_EINVAL, as before */
done = 0;  held = 0;  poll = 0;  idle = 0
for (;;)
    key = spin_lock(&p->lock)                               /* a zeroed spinlock is open: no state test before it */
    moved = 0
    ringmode = ring configured && PF_IRQ && !p->panic && !poll          /* decided on every round: stop and panic are seen */
    if (!kw_dev_is_ready(dev))  n = KW_ENODEV
    else if (ringmode)
        n = kw_ring_put(&p->tx_ring, buf + done, min(len - done, KW_SERIAL_BURST));  kw_uart_tx_irq(dev, 1)
        if (held) p->tx_wait = (n == 0)                     /* only the holder of tx_lock writes the flag */
    else                                                    /* polled: no ring, no interrupt, panic, or a caller that cannot wait */
        moved = serial_tx_pump(dev)                         /* ring to FIFO first: older bytes stay in front; 0 without a ring */
        n = moved != 0 || kw_ring_used(&p->tx_ring) != 0 ? 0 : kw_uart_fifo_fill(dev, buf + done, min(len - done, KW_SERIAL_BURST))
    spin_unlock
    if (n < 0) break
    done += n;  if (done == len) break                      /* the fast path ends here: one lock hold, one jump */
    if (n != 0 || moved != 0) { idle = 0;  continue }
    /* nothing moved: the slow path */
    if (!ringmode)                                          /* polled wait, at most KW_SERIAL_POLL_TIMEOUT_US without progress */
        idle += KW_SERIAL_POLL_STEP_US;  if (idle > KW_SERIAL_POLL_TIMEOUT_US) break
        kw_drv_udelay(KW_SERIAL_POLL_STEP_US)
    else if (held) (void)kw_sem_take(&p->tx_sem, ticks of 1 s)          /* token or safety time-out: look again */
    else if (!kw_drv_can_block()) poll = 1                  /* handler, interrupts masked, boot: this call drains the ring itself */
    else { n = kw_drv_mutex_lock(&p->tx_lock);  if (n != KW_OK) break;  held = 1 }  /* one waiter per port; the next round sets tx_wait */
if (held) kw_drv_mutex_unlock(&p->tx_lock)
return done != 0 ? done : n < 0 ? n : KW_ETIMEOUT           /* nothing sent and no error: KW_ETIMEOUT as in bus-class, never 0 */
```

- **`tx_lock` stays in a port with a transmit ring, but only a writer that must wait takes it** (and flush and configure). Without a transmit ring the port has no mutex (INT-07: 32 B of RAM per port): no writer ever waits
  for another, flush and configure do their work in pieces under the port lock and test readiness in each. The first form of this section had no mutex, a count of waiters
  and a chain of gives; with two writers it lost wake-ups at stop and at kill, and its count ran below zero [T check/e5: 12, 4 and 6 stuck
  states]. Now the fast path (the bytes fit) is one port-lock hold and nothing else. A writer in ring mode that finds the ring full takes
  `tx_lock`, so at most one thread per port waits for `tx_sem`; `tx_wait` stays the flag of bus-class 4.3, written by that thread under the port
  lock and cleared by the service when it gives the token. The waiter holds a mutex, so `kw_thread_scan_range()` does not abort it between the
  token and its next look. `kw_serial_port_stop()` is unchanged: port lock, interrupts off, both semaphores given once, then through `tx_lock`
  ("the writer inside has left"); writers that queue for the mutex get it one after the other, see "not ready" and return. Interleaving model
  [T `exp/tx_wait_lock.py`]: 1 to 3 writers, rings of 2 to 8 bytes, bursts of 2 and 4, with and without stop, with and without the kill of a
  writer that holds no mutex: 48 configurations, 0 stuck states. The model becomes a test of the serial class, with these rows.
- **`kw_serial_tx_service()` and `serial_tx_pump()`.** `serial_tx_pump(dev)` (static, port lock held): the filled part of the ring is offered to
  the driver in place, and only what the driver took is dropped: `q = kw_ring_span(&p->tx_ring, &avail); n = kw_uart_fifo_fill(dev, q,
  min(avail, KW_SERIAL_BURST)); kw_ring_skip(&p->tx_ring, n); return n`. No byte waits outside the ring, so `tx_hold` and `tx_held` leave the
  port. It needs two functions of the ring library, which has init, put, get and used today: `kw_ring_span()` (pointer to and length of the
  contiguous filled part) and `kw_ring_skip()` (drop n bytes), about 30 B together [E]. The service is one lock hold per interrupt:
  `if (!p->panic) { serial_tx_pump(dev); used = kw_ring_used(&p->tx_ring); if (used == 0) kw_uart_tx_irq(dev, 0); if (p->tx_wait && used <=
  KW_CFG_SERIAL_TX_RING / 2u) { p->tx_wait = 0; wake = 1; } }`, unlock, `if (wake) kw_sem_give(&p->tx_sem)`. It clears the flag exactly when
  it gives the token.
- **A caller that cannot wait** (handler, interrupts masked, before the scheduler) is not asked at the entry. With room in the ring its bytes go
  into the ring like anybody's. With the ring full it switches to polled mode for the rest of the call: under the port lock it moves the ring
  into the FIFO itself, which such a caller may do, and then its own bytes directly. Nothing is lost and the order holds (bus-class 6.2:
  "polled writes from a handler ... every writer gets its len"). The first form only waited there and dropped the rest [TLC-09].
- **What changes for users:** a write of at most 16 bytes that fits is one piece; longer writes of two threads to one port may mix at 16-byte
  borders (bus-class D11 made every write atomic under `tx_lock`; N4, accepted: 13:25; the comment of `kw_serial_write()` says it). `printf()` already mixed at 32. Two threads that send framed data over
  one port need a lock of their own, as they did for any message of more than one call. The console has such writers in the firmware itself: log lines
  from the system work queue, status and transfer lines from the shell thread. They use `kw_serial_write_atomic(dev, buf, len)` (OP-07): one mutex around
  `kw_serial_write()`, so calls of it never mix with each other; N4 stands for everybody else, who pays nothing (bus-class 3.3, 4.3).
- Model [T]: 109 cycles for 1 byte, 349 for 16 (was 116 and 1,406 in the same model without mutex and tests, 511 and 1,861 [M] with them); with
  the lock as functions, as on several cores, 131 and 371. The tests of the slow path add about 5 cycles to a round that completes [E]. The
  driver's loop of 16 bytes is 277 cycles, which is the masked stretch.
- `kw_serial_read()`: as in bus-class 4.3 with `kw_uart_fifo_read()` in the place of the `poll_in` loop. A burst that ended at a byte with an
  error flag and stored nothing goes round again while the FIFO is not empty, instead of answering `KW_EAGAIN` with data waiting [TLC-24].
  `kw_serial_rx_service()`: one lock hold per burst: `fifo_read` into 16 bytes on the handler stack, `kw_ring_put()` once, callbacks after the
  unlock as before.

### 6.2 Buses (I2C, SPI, SPMI): one lock per operation of a consumer

The first form of this section let a consumer claim a bus and call the controller without lock and state test. It is withdrawn. The SPI NOR
driver has no lock of its own: the bus lock IS its lock (BC D5: partitions of one chip and the file system exclude each other through it, and
suspend and remove wait for a running operation by taking it), so the claim let two threads into the controller at once and let suspend switch
the clock off under a transfer [TLC-01]. A program that holds no mutex is aborted in the middle of a transfer by `kw_thread_scan_range()`, and
nothing ended the claim of a dead program [TLC-02]. What stays is the part of the gain that was real: not to lock twice.

```c
/* For the holder of kw_spi_lock(bus): kw_spi_transfer() without its own lock round trip. Parameters, argument checks and results of
 * kw_spi_transfer(), but no state test and never KW_ENODEV (INT): kw_spi_lock() found the bus ready under this lock, and suspend and
 * remove wait for it. KW_EPERM: the caller does not hold the bus lock (one compare with the owner that the recursive mutex keeps). Thread. */
int kw_spi_transfer_held(/* the parameters of kw_spi_transfer() */);
```

`kw_spi_transfer()` is: lock, state test, the same body, unlock (one body with two entries, no second copy). `spi_nor_op()` (BC 4.6) keeps `kw_spi_lock()`
for the whole operation, as today, and its detection takes the same lock (13:25); both call `kw_spi_transfer_held()` inside instead of `kw_spi_transfer()`: one mutex round trip per operation
instead of one per operation plus one per transfer; its suspend and remove are unchanged. Gain per transfer inside an operation: the recursive
mutex round trip and both state tests, about 215 of the 678 cycles of a 4-byte SPI transfer on one core, about 620 on two cores with
the software lock [E from M]. A program or a loadable driver uses the same pair; under `kw_spi_lock()` it holds a mutex, so the unload scan
does not abort it inside a transfer. The controller operations (`kw_spi_ctlr_transfer()` and the like) stay what bus-class made them: called by
the core only, lock held, arguments checked, not exported (2.2, kind 2). I2C and SPMI get no `_held` form: no consumer of the designs holds
those buses over several transfers on a fast path, and the recursive bus mutex of BC D5 serves the others unchanged. There is no `claim`
member, no field `bus_users` and no generator source `siblings`: a base board and its derivative behave the same whether one device or several
sit on a bus.

### 6.3 Storage, eMMC, DMA, and a rule for every driver

Their entries keep the shape of bus-class 4.1 and emmc 4.1: one lock, the state under it. The file halves go (`kw_emmc_file.c`, the file read and
write of the flash and block cores, `file_ro()`). **The partition layer loses its second table** (point 2 of the order: one jump, no second
table). `kw_part_read()` and its four companions branch on the generated byte `kw_storage_class[p->storage]` (one per entry of `kw_storage[]`; `struct kw_partition` does
not change; 13:25) (`flash`, `block`, `mmc`; an arm exists only for a class that the image has) and call the class function directly, with the conversion that the glue function made
written in the arm: the one-jump function for flash and block, `kw_emmc_*()` for mmc. `struct kw_storage_ops`, the tables
`kw_<class>_storage_ops`, the generated `kw_storage_ops[]` (R-DT-2) and the glue functions go: one indirect jump instead of two and no 13-cycle
glue frame, about 15 cycles per call on M0 [E], and no fifth argument on any flash call. Not run as code. **Poll helpers on the slow path only:** a transfer loop tests the
status register inline and calls `kw_reg_poll32()` only when the first test fails; 65 % of the 2,262 cycles of a 16-byte partition read were
20 such calls in the model controller.

## 7. Kernel services and the interrupt entry

- **K1, one core** (`KW_CFG_NUM_CORES == 1`, no lock statistics or debug), built-in code: `kw_spin_lock() _unlock()` and `kw_irq_lock() _unlock()`
  are `KW_THIN` functions of `kw/kw.h` in the form of 2.2 (the prototype, and the body under `#ifndef KW_MODULE_BUILD`) over
  `kw_arch_irq_save() / _restore()` of `kw_arch_cpu.h` (`mrs; cpsid` 5 cycles, `msr` 4, against 18 and 21 as calls [M]): 22 cycles per round
  trip [T: 131 -> 109]; semaphore give + take 133 -> 78, and smaller [T research 4.4]. `kernel/kw_kernel.c` holds
  `KW_EXPORT_THIN(kernel, kw_spin_lock);` and its three companions in the place of today's bodies, so the real functions that modules call come
  from the same text. (`static inline` in the header beside a real function of the same name does not compile: "redefinition" with GCC 13.3 and
  Apple clang; the `KW_THIN` form compiles on both with the project warnings [T check/e1].) The architecture functions that such a body uses are not `static` either
  (13:25: `inline __attribute__((always_inline))`, `arch-locks.md` 3.2): C11 6.7.4p3, and GCC stops in every file but the one with the real copies, the only one e1 had. Several cores, lock statistics or debug: plain
  functions with `KW_EXPORT`, unchanged. A module sees a plain prototype in every case, so its keys do not depend on the number of cores.
  `kw_key_t kw_arch_irq_save(void)` keeps the type and the name of arch-locks; it is inline on the targets and remains a real function on the
  host port, where K1 and K2 save only the call layer above it.
- **K2:** `kw_thread_self()` and `kw_is_in_isr()` in the same form on one core. `kw_thread_self()` becomes one load: today it reads
  `kw_current()` between `kw_arch_irq_save()` and `_restore()`, which one core does not need for one aligned word. The variable behind
  `kw_current()` on one core therefore gets a declaration in `kw/kw.h` for built-in code (`extern kw_thread_t *kw_cur_up;`, written by the
  kernel only; the kernel package fixes the name). `kw_is_in_isr()` is `kw_arch_in_isr()` of `kw_arch_cpu.h` (`mrs ipsr`).
- **K2a:** on the lock backend `KW_ATOMIC_UP` the three atomic functions are `KW_THIN` as well (interrupts masked around the operation: about 15
  cycles instead of the 42 of `kw_atomic_inc()` as a call [E from call-cost 3]) and exported with `KW_EXPORT_THIN`. SH 12 declared them `extern`,
  not inline, whenever `KW_CFG_MODULES` is 1, "because the export step reads the declarations from the firmware build"; the export step now
  reads them in the module's view (3.2, 4.2), so that reason is gone.
- **K3:** `memcpy()`, `memmove()`, `memset()` of `lib/libc/string.c` move words when the pointers are aligned: 16 B 204 -> 74 cycles, 512 B
  6,156 -> 1,314, 18 -> 58 B [T]. This also shortens the masked copy of `kw_msgq_send()` (276 cycles for 16 B).
- **K4, no function that only passes its arguments on.** GCC makes no tail call on ARMv6-M: such a layer costs 13 cycles, 8 B of code and 8 B of
  stack. It is an inline function, an alias (`KW_EXPORT_AS`), or it does not exist. `kwlint.py --thin <allow file>` lists every function of at most
  12 B that contains a call and fails for one that `tests/thin-allow.txt` (the real copies of 2.2) does not name.
- **K5, only with a proof (13:25):** the short mutex path (`kw_mutex_lock()` + `kw_mutex_unlock()` 204 -> about 88 cycles in the research model). Package TL2 examines it with the
  model checker of `arch-locks.md` 6.1 and takes it only if every property of the present mutex holds: the owner is known to the waiters, priority inheritance, `KW_EISR`, abort,
  1 to 4 cores, every lock backend (and the two conditions of research 4.2); else it reports why not. The budgets below count today's mutex.
- **Interrupt entry.** `kw_irq_devs[KW_DT_NUM_IRQS]` (device pointers, NULL = none) replaces `kw_irq_dev[]` (numbers into `kw_devices[]`), and `isr`
  is the first member of `struct kw_driver`:

```c
void kw_irq_dispatch(uint32_t line)
{
#if KW_DT_NUM_IRQS > 0 && KW_DT_NUM_DEVICES > 0
    if (line < KW_DT_NUM_IRQS) {
        const struct kw_device *dev = kw_irq_devs[line];
        if (dev != NULL) {          /* a line is on only between a successful probe and the unbind: drv and isr are set */
            if (dev->drv->isr(dev) != 0) { idle_count[line] = 0; return; }
            if (++idle_count[line] < KW_IRQ_IDLE_LIMIT) return;
            idle_count[line] = 0;
        }
    }
#endif
    /* kw_soc_irq(), the spurious count and kw_arch_irq_disable(): unchanged */
}
```

  47 -> 39 cycles and 88 -> 72 B [T]; from the line to the handler 71 -> 63 cycles on a Cortex-M0 behind the ROM relay (33 of them are the exception
  entry and the relay); 3 B more per line. Three dependent loads and one jump (before: four loads, two literals, four tests). The handler of a
  loadable driver is reached the same way.

## 8. Compiler and placement

- **Everything stays `-Os`; no file is built for speed.** `-O2` is slower than `-Os` on M0 and buys 9 to 13 % on M3 for 65 % more code [T research].
  The rule "`kw_device.c` at `-O2`" is void: its reason, the checks of the file calls, is gone.
- **Speed comes from the form of the source:** `always_inline` on one-jump functions and one-core locks (plain `static inline` is not enough at `-Os`:
  49 instead of 36 cycles once GCC keeps one out-of-line copy [T research]); no `flatten` (8,592 B for one mutex pair).
- **Link-time optimisation** stays the argument `LTO` of `kw_add_objects()`, default OFF. Nothing here needs it.
- **Alignment:** none (`-falign-functions` does nothing at `-Os`, and nothing is gained on M0). **Code in RAM:** the firmware runs from code RAM. A
  module's block should come from the free rest of code RAM (`__kw_code_free_start`) before data RAM is used (N2).
- **Options:** none added. Removed: `KW_CFG_SERIAL_FILE I2C_FILE SPI_FILE SPMI_FILE FLASH_FILE BLOCK_FILE MMC_FILE TIMER_FILE WATCHDOG_FILE CLOCK_FILE`
  and `KW_CFG_POSIX_OPEN_MAX`.

## 9. Isolation (`KW_CFG_USERSPACE`, default 0)

- **Off:** no gate, no table, no test on any path; the loader fills a literal with the address of the function. Kept true by the budgets of section
  10, which are measured with the option off, and by a deny list of `kwlint.py` for such images (`kw_gate*`, `kw_user*`, `kw_arm_svc*`).
- **On:** the loader fills the same literal with the gate of the same name (decision M23); the module file does not differ. One system call costs
  +530 to +592 cycles on Cortex-M0+, +225 to +256 instructions on M3 [M]: two exceptions with two C handler runs 240, dispatcher 194,
  `kw_thread_self()` three times 50, MPU 48; a checked buffer +60.
- **What this design changes there:** `ioctl()` with its copied argument goes (+932, the dearest gate); K2 takes about 40 cycles out of the
  dispatcher on one core [E]. An isolated program can import exactly the names that have a line in a `*.gates` file: the POSIX names as before, and a
  class function once its area writes the line (SPEC `dev:CLASS`: the dispatcher accepts only an entry of `kw_devices[]` of that class that a built-in driver serves; buffers by their length; class
  `gate:kw`: `KW_EINVAL` for a bad argument; `posix-isolation.md` 3.8; IP-2). Such a program needs no reference, so `kw_dev_get()` / `kw_dev_put()` and the three state functions are `deny`: a program that is to run
  isolated does not call them. The gate tables hold the names that the export table of the image holds and no others, so a group list and `EXPORTS_FOR` keep their effect (IP-5). With the option on every
  exported name of the image stands in exactly one `*.gates` file, with a gate or as `deny NAME`; a name in none or in two is a build error of `kwgate.py` (13:25). A denied
  name fails the load with `KW_ENOSYM`; the same file loads unisolated. One-jump functions are imports (2.2), so no program can jump into a driver
  in unprivileged mode.
- **Guard below the kernel stack of a user thread** (13:25): part of the isolation package, with a test that overflows the stack (`posix-isolation.md` D25, 6.4 U15).

## 10. Limits as tests

`tests/emu/paths/`: `paths.c` (one function per path between two marks, in the image `paths` of the boards `emu_m0_s`, one core, and `emu_m0`, two
cores with the software lock; isolation rows on `emu_m0p`; the module rows need `CONFIG KW_CFG_MODULES=1`, which is no default any more: OP-06; the information block
is written by `scripts/kwemu/bootstub.py`, else the image of `emu_m0` runs on one core: OP-02), `budgets.tsv`, `test_paths_m0.py` (label `emu`, part of `check-emu`). kwemu (schedule
`cycles`) gives per path:

- **Limits** (the test fails above the budget): cycles; the longest masked stretch; bytes = the `nm -S` sizes of the functions the trace passed.
- **Exact numbers** (the test fails when the value differs, up or down):
  - indirect jumps: every write to the program counter that is neither a direct branch nor the return of the innermost open call. The tracer
    keeps a shadow stack of return addresses, so `blx`, a `bx` to another target and the `pop {r0, pc}` that ends an M0 veneer all count; a
    veneer that comes back shows as one jump more.
  - locks: the outermost lock sections the path enters. One core: every change from interrupts on to masked, by the inline `cpsid` or inside a
    lock function alike. Several cores: every outermost spinlock acquisition. By this rule a mutex round trip is 2 and a semaphore give 1.
  - state reads: loads from the state object of the device under test (a read watch of kwemu; to add if it has none).

A repeated check, a lock taken twice or a wrapper that returns therefore fails the test even when its cycles would hide in a margin [TLC-17:
three planted entry tests in `kw_serial_write()` cost 10 cycles, far inside a margin of 12 %].

Budget = expected + about 12 % until the package that implements a path has measured it. From then on the cycle, masked and byte budgets are the
measurement + 2 % (at least 4 cycles), and the exact columns are the measured numbers. `budgets.tsv` records the compiler version of the
measurement in its first line; with another compiler the test skips the three limit columns with a message and still tests the exact columns.
A number of `budgets.tsv` changes only by an edit that states the reason in the same line. A value more than 15 % below its budget prints
"tighten". Bytes: section 11 holds the sizes this design knows; the byte budget of a path is written by its first measurement and has no column
below.
Table: `python3 tests/emu/test_paths_m0.py --table [--md]`, or the target `path-report`. The target `doc-paths` writes `doc/generated/paths.md`,
which the performance page of the documentation includes; `check-tools` compares the rows, the columns and the exact numbers of the committed
file with a fresh one, not the cycles (one cycle more, or another compiler, does not fail a build whose budgets hold). M3 and M7 have no
cycle-exact simulator in the tree: time on them is measured on the first board (DWT cycle counter); until then the M0 budgets stand for all.

Jumps, locks and state reads below are those of the layers above the driver's function; the model driver's own (by driver rule 6 one lock and
one state read) are added when the first run writes the row.

| Path (one core unless said; "module" = called from a loadable program) | Before [M] | Expected | Budget, cycles | Indirect jumps | Locks | State reads | Masked |
|---|---|---|---|---|---|---|---|
| `kw_sem_give()`, nobody waits; the same from a module | 71; 89 | 45; 46 | 52; 54 | 0; 1 | 1 | 0 | 30 |
| `kw_mutex_lock()` + `kw_mutex_unlock()` | 204 | 160 | 180 | 0 | 2 | 0 | 55 |
| `kw_wdt_feed()` built in; module | 30; 28 | 28; 42 | 32; 47 | 1; 2 | 0 | 0 | 0 |
| `kw_serial_write()` 1 B; 16 B | 511; 1,861 | 130; 370 | 150; 420 | 1 | 1 | 1 | 60; 310 |
| `kw_serial_write_atomic()` 16 B (OP-07) | - | 540 | 610 | 1 | 3 | 1 | 310 |
| the same as the first of the two, module | 529; 1,879 | 131; 371 | 152; 422 | 2 | 1 | 1 | 60; 310 |
| `write(1, buf, n)` 1 B; 16 B, module | 879; 2,229 | 175; 500 | 200; 560 | 2 | 1 | 1 | 310 |
| `printf("%d\n", 12345)`, module | 3,158 | 1,150 | 1,300 | 4 | 2 | 2 | 130 |
| `read()` 16 B of a cached file, module | 1,088 | 690 | 780 | 1 | 2 | 0 | 55 |
| `kw_spi_transfer()` 4 B; `kw_spi_transfer_held()` under `kw_spi_lock()` | 678; - | 630; 415 | 700; 465 | 1 | 2; 0 | 2; 0 | 55 |
| `kw_part_read()` 16 B, SPI NOR | 2,262 | 1,200 | 1,350 | 2 | 2 | 2 | 55 |
| interrupt line to the driver's handler | 71 | 63 | 68 | relay and entry, + 1 | 0 | 0 | - |
| received byte to the return of `kw_serial_read()` | 1,665 | 1,500 | 1,650 | + 2 | 3 | 2 | 320 |
| import of a module, extra per call | 18 | 1 | 2 | 1 | 0 | 0 | 0 |
| two cores: `kw_serial_write()` 1 B; 16 B | 1,368; 5,640 | 345; 590 | 400; 670 | 1 | 1 | 1 | 260; 510 |
| two cores: `write(1, buf, n)` 1 B; 16 B, module | 2,146; 6,424 | 390; 720 | 450; 820 | 2 | 1 | 1 | 510 |
| isolation on: extra per system call | 530 to 592 | 500 to 560 | 600 | + 1 | 0 | 0 | - |

"Expected" is [T] for the serial, class, dispatch, import and copy parts and [E] where a path is the sum of such parts with kernel numbers of [M].
The module value of `kw_wdt_feed()` is the built-in value + 14 [T check/e3: 26 against 40 for the whole caller]; "before" is today's module with
the table access compiled in [M call-cost 6]. The SPI and partition rows contain the model controller, whose loop the rule of 6.3 shortens, and
the partition row one mutex round trip of the NOR driver per operation (6.2); their budgets are set by the first measurement.

## 11. Bytes per feature

| Feature | Before | After |
|---|---|---|
| driver object; device object | 52 B; 16 B | 24 B; 20 B |
| driver core (1,942 B on M0) | file calls and defaults about 300 B [E] | 0; with modules + about 220 B and 64 B of RAM for the holds (3.4) [E] |
| file functions of a class in an image with modules | 20 B per class | 0 |
| class tokens | 8 B per class in the firmware, a slot per including source in a module | 0: no token (IP-2) |
| real copies of one-jump functions | 0 | about 15 B + 8 B of table each on M0, only in images with modules and only for exported groups. Measured for the 31 functions of the first form: 468 B + 248 B of table = 716 B on M0, 608 B on M3 [T check/e2]; 24 class functions now: about 550 B [E]; the three state functions + 26 B and 24 B of table (IP-2) |
| `kw_api_none` | 0 | 72 B (16 entries: INT-13), only in an image with a device that waits for a module |
| serial port | a mutex per port, taken by every write; `tx_hold`, `tx_held`; write path 78 B in the model | the mutex exists only with a transmit ring and only a writer that must wait takes it (INT-07: a port without rings is 32 B, was 64); no held byte; write path about 100 B [E] (the fast path alone: 68 B in the model) |
| POSIX tier 1 without files | about 3,190 B, RAM 160 B | about 2,400 B [E], RAM 24 B (13:25: 8 B per process slot) |
| imports of 9 modules, M0 / M3 | 516 / 376 B | 324 / 320 B [T research] |
| `memcpy`, `memset` | 18 B each | 58 B each |
| interrupt table and dispatch | 1 B per line + 88 B | 4 B per line + 72 B |
| export table | 8 B per name; class sets added automatically | 8 B per name; only chosen groups, or only what named modules import |
| purges for modules (3.4) | pins | `kw_dev_cb_purge()` and 40 to 60 B per class with callbacks; `timer_mod.c` about 80 B [E] |
| file-system wrapper | lock callbacks handed to littlefs | list of open objects, 4 B per object; `kw_fs_purge()`, `kw_fs_root()`, `kw_fs_set_root()` about 90 B [E] |
| partition layer | `kw_storage_ops[]`, three tables of 20 B, glue functions | one branch per partition function: about the same [E] |

## 12. Changes to the area documents

Declarations stand in the section named. "void": the text no longer holds. DT = `dt-driver-model.md`, BC = `bus-class.md`, PX =
`posix-isolation.md`, MS = `modules-symbols.md`, SH = `decisions/shared.md`.

| Place | Replaced | By |
|---|---|---|
| SH 11 | `kw_irq_dev[]` and the chain to `isr` | 7 |
| SH 15; SH 21 (07:30 point 4, 10:50 point 10); carried in: 13:25 | manifests, class tokens, automatic class sets, `EXPORTS_IF` | 4.1, 4.2; `kw_add_image(... EXPORTS ALL \| <group>... [EXPORTS_FOR <module>...])`; no token (IP-2) |
| SH 16 | steps 4 and 6; contract of `kw_posix_purge()` | step 4 calls `kw_dev_cb_purge(lo, hi)` behind `kw_driver_unregister_range()`, and a result other than 0 counts as "alive" in step 5 (3.4 item 4); step 6 first calls `kw_dev_purge(lo, hi)` and `kw_fs_purge(lo, hi)` (3.4 items 3 and 5); the POSIX purge closes nothing while a thread of the program lives and may wait for the file system's mutex (5) |
| SH 12; `arch-locks.md` D5 | the atomic functions are `extern`, not inline, whenever `KW_CFG_MODULES` is 1 | K2a (7) |
| DT 3.2.1, 3.2.3 | `mandatory-ops` of `serial`; `kw/dtcfg/<driver>.h` | 3; adds `extern const struct kw_<class>_ops <driver>_api;` (nothing for class none) |
| DT 3.7.2 | `struct kw_ofile`, `KW_IOC*`, `struct kw_driver`, `struct kw_device`, file calls, defaults, `KW_CLASS_OPS`, `kw_irq_dev[]`, `KW_IRQ_NO_DEVICE`, `kw_dev_class_ops()` | 2.1; `extern const struct kw_device *const kw_irq_devs[KW_DT_NUM_IRQS];` `uint32_t kw_dev_purge(uintptr_t lo, uintptr_t hi);` `uint32_t kw_dev_cb_purge(uintptr_t lo, uintptr_t hi);` (3.4) debug form `const void *kw_dev_api(const struct kw_device *dev);` |
| DT 3.12, 3.15, 3.16 | class pattern and token; rule 12; `core.exp`, `dma_cache.exp` | 2.2, 2.3; rule 12 of 2.3 and a rule 14 (6.3); lines, groups `device`, `device_drv` |
| DT 4.1.7, 4.2, 4.5, 5 | device initialisers; file calls, register, unbind; dispatch; `-O2` | 2.1 in `scripts/kwdt/emit.py`, and `SIG_VERSION = 'kwdt2'` in `binding.py` (every compatible id changes: driver modules of the old layout no longer bind), NULL for class none; 2.1 (three places write `dev->api`), 3.4 (holds by the module of the call); 7; void |
| DT 6.2 | checks of the file calls in `test_drv_core.c` | removed, each with its line in `tests/check-inventory.removed`; new checks for `kw_dev_class[]`, `kw_storage_class[]` and `kw_dev_hold_mark()` (13:25), for `kw_api_none` (also after a failed probe of a loadable driver), for the holds (get in a module's thread and put in the loader's thread; get in a handler; a put without hold; a program killed with a reference, with `KW_CFG_DRIVER_MODULES` 0 and 1) and for the callback purges; "get and put each as the last statement of a module function" on the host, and the compile check for Cortex-M3 (IP-1) |
| DT D8, D18, D24, 3.4 (printed output), 4.1.5, 4.3 (R2, R3), 6.5 (lint rule), 7, 8 (grep) | text, examples and rules that name the file calls, the six mandatory callbacks or `class_ops` | 2.1 to 2.4; lint rule: a driver object names `probe` and `api` |
| BC D5, D7, D19, D30 | recursive bus mutex; device files; whole-device files; tokens | stays, and SPI gets `kw_spi_transfer_held()` for its holder (6.2); void; void; 4.1 |
| BC 3.1 | "File operations", "Class token and registration" | 2.2, 2.3 |
| BC 3.2 to 3.12 | `kw_<class>_fopen .. _fioctl`, every `KW_*_IOC_*` and its structure, `KW_UART_ONLCR`, tokens | removed; one-jump functions in the form of 2.2; the functions of 2.4 |
| BC D10, D11, 3.3, 4.3 | `struct kw_serial_ops`; `tx_lock` at every write, "a thread's write is atomic"; `tx_hold`, `tx_held`; `kw_uart_poll_in() _out()`; write, read, service; burst 32 | 6.1: `tx_lock` stays in the port and only a writer that must wait takes it; writes are one piece up to 16 bytes (N4) |
| BC 3.4 | "modules write through their file descriptors" | a module writes with `kw_serial_write()` on a device from `kw_dev_find()`, or with POSIX |
| BC 3.7, 4.1, 4.6 | SPI functions; entry shape; `spi_nor_op()` | adds `kw_spi_transfer_held()`; `kw_spi_transfer()` = lock, that body, unlock; `spi_nor_op()` calls it under its `kw_spi_lock()` (6.2). I2C, SPMI, the bus structures and suspend / remove: unchanged |
| BC 3.14, 4.7, 5 | manifests and registration keys; file read and write, `file_ro()`; ten `_FILE` options | lines, key `uses=kw_driver,kw_<class>_ops,<class part>` (3.3); removed; removed (8) |
| BC `kw/drivers/storage.h`, R-DT-2, the storage glue of the flash, block and mmc cores | `struct kw_storage_ops`, `kw_<class>_storage_ops`, `kw_storage_ops[]` | the branch of 6.3 on `kw_storage_class[]` (13:25) |
| BC 3.5, 3.12 | `kw_hwtimer_set_alarm() _set_periodic()` as seen by a module; `KW_CFG_WDT_NOWAYOUT` in the file close and the stop ioctl | 3.4 item 4 (`timer_mod.c`); in `kw_wdt_stop()` (2.2), with its test row |
| BC 3.3, 3.6; `dma.md` 4 | callbacks into modules | `kw_serial_purge()`, `kw_i2c_target_purge()`, `kw_dma_purge()` (3.4 item 4) |
| BC D1, D12, 4.13, 4.14, 7, 8, 9; test rows in 6.1, 6.2, 6.3, 6.5, 6.6, 6.8, 6.10, 6.11 (grep) | text and tests on device files, ioctl and `tx_lock`; 6.2 "two threads ... write 200 lines of 20 bytes: no line is split" | follow this document; that row becomes "lines of at most 16 bytes are never split, every byte arrives once"; new rows: the interleaving model of 6.1; polled writes from a handler with ring 0 and ring 16 lose no byte |
| `dma.md` 3.1, 3.6, 8 | token block; manifests; "Modules" | removed; lines, groups `dma`, `dma_drv`; 4.1 |
| `dma.md` 4.1 to 4.4, D22, D23 (grep) | `KW_CLASS_OPS`, the token, the driver objects with `.init .open .read .ioctl .class_ops` (text that its work package marks "verbatim") | 2.1 to 2.3: the objects are rewritten, and "verbatim" then refers to the new form |
| `emmc.md` 3.1, 3.2, 3.7, 4.10, 5, 6.7 | the `kw_mmc_f*` block with the paragraph behind the header, token; `KW_MMC_IOC_*`; manifests; `kw_emmc_file.c`; `KW_CFG_MMC_FILE`; the gate of the five file functions | removed; 2.4; lines, groups `mmc`, `mmc_drv`; deleted; removed; void |
| `emmc.md` 3.5, D13, 2, 6.4, 6.5, 8, 9 (grep) | both driver objects (`.open = kw_mmc_fopen ... .class_ops`); text and tests on the device file; the storage table of mmc | 2.1 to 2.4; 6.3 |
| PX D2, D9 to D13, D19, D20, 4.1, 4.2 | tiers; descriptors, console, paths, blocking, end of a program, ioctl | tier 1 `open close read write lseek`, tier 2 `perror fsync fstat isatty`; section 5 |
| PX 3.1, 3.2, 3.3 | `KW_O_NONBLOCK KW_O_FILE_ KW_O_TTY_ KW_O_BUSY_ KW_F_GETFL KW_F_SETFL`; `kw_posix_ioctl() _fcntl()`, `kw_px_get() _put() _final()`; `sys/ioctl.h`, `fcntl()` | removed, `KW_O_USER_MASK 0x0E0B`; removed, `struct kw_px_file` (5), which `kw_px_file_*()` take; removed |
| PX 3.4, 3.5, 3.6, 3.8, 3.9, 5 | `kw_vfmt()`; manifests; union `px_errno`; gate class `KW_GA_IOC` and the line `ioctl`; `KW_POSIX_EXPORTS`; `KW_CFG_POSIX_OPEN_MAX` | 5; lines; a plain `int px_errno`, and `uintptr_t px_uerr` only with isolation (13:25) (`kwmod.py` reported `abi-blind: kw_thread`); removed; removed; removed |
| PX D4, D14, D15, D26, D31, 3.7, 3.10, 3.11, 4.3, 4.8, 4.13, 6, 8 (grep) | text, tests and sizes that rest on descriptors of devices, `ioctl`, the descriptor table or its reference count | section 5: process 0 keeps its slots, `kw_posix_init()` writes `KW_PX_FREE`; no call starts or stops the port (INT-07) |
| MS D1, D2, D9, M6 | veneers; manifests; class tokens | 3.1; 4.2; none, `KW_MODULE_NEEDS()` goes too (IP-2) |
| MS 3.5 to 3.9 | `*.exp` files; `exports <manifests>`; compile arguments; `kw_image_exports()` | lines (the grammar stays inside the tool); 4.2: two commands, `exports` (keys, SDK; depends on the sources and the depfiles of the scan) and `table` (groups and `--for`; depends on `exports.json` and the `.kwm` files); 3.1; `kw_image_exports(<image> <dir> "<groups>" "<modules>" <objects-var>)` makes both |
| MS 4.1.2, 4.3, 4.4 | probe; `cmd_exports`, `cmd_stubs`, `stub_text`, `cmd_pack`, `relocate`; unload; `kw_mod_base()` | compiled with `-DKW_MODULE_BUILD=1`; the scan of 4.2 with markers that carry file and line, new `cmd_table`, `__kwk_NAME` and the first literal as slot (3.1); `kw_dev_cb_purge()`, `kw_dev_purge()`, `kw_fs_purge()`; answers in every context and for an entry in every state (3.4 item 3) |
| MS 2, 3.3, 3.6, 4.2, 6, 8 (grep) | text and tests on veneers, manifests and class tokens | sections 3 and 4 |
| `tree-build.md` | `EXPORTS <manifest>`; `string.c`; tools | 4.1; K3; `KW_THIN` in `kw/linker.h`; targets `path-report`, `doc-paths`, `export-report`; `kwlint.py --thin`; `kwcheck.py --rule export-place`; `kwsize.py exports`, `kwcheck.py --rule removed-names`; `kw_ring_span()`, `kw_ring_skip()` in the ring library (6.1) |
| `arch-locks.md` | lock and thread calls; `kernel/*.exp` | K1, K2, K2a in the form `KW_THIN` + `KW_EXPORT_THIN`; `kw_key_t kw_arch_irq_save(void)` and `void kw_arch_irq_restore(kw_key_t key)` keep their types, inline in `kw_arch_cpu.h` on the targets, functions on the host; the declaration that K2 needs; lines |
| file system (`kw_fs.h`, `kw_fs.c`) | lock callbacks given to littlefs | R-FS-2 and R-FS-3 (5, 3.4 item 5) |
| `systems.md` 8; `boot-firmware.md` 2 (grep) | `diag.exp` through `EXPORTS_IF`; `boot.exp` (`kw_boot_info`, `kw_update_*`) | lines in the groups `diag` and `boot` (4.1) |
| `briefs/foundation.md` 323-414, 542-576 (grep) | the driver model with file calls that the authors of wave 2 read | a note at the head of both passages that points here |
| implemented tree (grep) | `scripts/kwdt/lint.py` (`MANDATORY = init open close read write ioctl`), `emit.py`, `binding.py`; `tests/tools/test_kwdt_lint.py`, `test_driver_core.py`, `test_driver_headers.py`, `golden/ref_m3_firmware/*`; `tests/drivers/core/test_drv_race.c`, `regtest_drv.c`, `test_empty.c`; `tests/emu/drv/core_m0.c`; the size assertion in `kw_device.c`; every stand-in driver in `drivers/*/`; `doc/drivers.md`, `doc/devicetree.md`; `scripts/kwmod.py` and its tests | TL1 (driver core, generator, lint); TL3a and TL3b (kwmod) |

**The list is checked, not trusted.** The rows marked (grep) were found in the design check by a search for the removed names over the
documents and the implemented tree; they were not read line by line here. `tests/removed-names.txt` holds those names (`kw_ofile`, `KW_IOC`,
`kw_dev_open _close _read _write _ioctl`, `kw_drv_*_ok`, `_nosup`, `class_ops`, `KW_CLASS_OPS`, `kw_<class>_f*`, `KW_CFG_*_FILE`,
`kw_storage_ops`, `tx_hold`, `kw_serial_start`, `kw_serial_stop` (INT-07), `kw_px_get`, `KW_O_NONBLOCK`, `EXPORTS_IF`, `kw_dev_abi`, `KW_MODULE_NEEDS` (IP-2), files `*.exp`). `kwcheck.py sources --rule removed-names` fails for
one of them in a source, header, script, test or `doc/` file of kw-rtos outside `tests/check-inventory.removed`. The conductor runs the same
list over the design documents once; every hit there is corrected or is a row above.

**Work packages.** TL1 driver core (`device.h`, `kw_device.c` with the holds and `kw_dev_cb_purge()`, `kw_irq.c`, generator and its lint rule,
core tests): before F5 and before every class package. TL2 kernel and libc (K1 to K4, K2a, `KW_THIN`, the two ring functions): with F4 or
directly after it. TL3a export lines (`kw_export.h`, `kwmod.py exports` and `table`, `module.cmake`, the existing `*.exp` turned into lines, the
key test of 4.4): tool half of F6. TL3b module calls (`-mlong-calls`, `stubs` and `pack` of 3.1): goes ahead (N1 accepted: 13:25); files
of either form load. TL4 `tests/emu/paths` with the kernel rows and `doc-paths`: after TL2; every later package
adds its rows. Class packages, after TL1: each header in the form of 2.2, serial as 6.1, SPI with `kw_spi_transfer_held()`, the partition
layer as 6.3, and for each class with callbacks its purge. TL5 file-system wrapper (R-FS-2, R-FS-3). POSIX: a step of its own, after the
serial class and TL5. Loader half of F6: the engine as designed, plus the calls of `kw_dev_cb_purge()`, `kw_dev_purge()` and `kw_fs_purge()`
(SH 16), and with their options `kw_sup_purge_range()` and `kw_log_purge_range()` at the places SH 16 names (OP-08). **Order (13:25):** TL1, TL3a, TL3b, TL5 and the memory functions of TL2 (K3, the ring functions) now; the kernel part of TL2 (K1, K2, K2a, K4 and
the examination of K5) and TL4 after the last package of F4 and before the review of F3/F4, which then reviews the thin form.

## 13. Contradictions met, and the decision

1. SH 21 asks for `kw_device.c` at `-O2`; `doc/BUILD.md` and `kw_image.cmake` build with `-Os`. Decision: `-Os` (8).
2. `/aliases` "gives `/dev/<name>`" (DT 3.1) against "no `/dev` paths" (11:24). The alias table stays as the names of `kw_dev_find()` (N3, accepted: 13:25).
3. PX D10 sets `KW_UART_ONLCR` in the serial class; BC D12 has no translation below the console. The POSIX layer translates (5).
4. `kw_posix_purge()` "never blocks" (digest 13.4) against "may take one file-system operation" (SH 16). Section 5.
5. The token covers `kw_device, kw_devstate, kw_driver` (SH 21) or `kw_device, kw_driver, kw_<class>_ops` (BC 3.1, DT 3.12). No token at all since IP-2:
   a module reads no state inline; tables by the registration key (4.4).
6. BC D5 "one lock per bus", but `spi_nor_op()` locks and then calls `kw_spi_transfer()`, which locks again. `kw_spi_transfer_held()` (6.2).
7. "Only the POSIX layer and the shell call `kw_dev_find()`" (DT), BC 3.4 sends modules to descriptors, and a module could not find an SPI bus
   (call-cost 6). `kw_dev_find()` is in group `device`.
8. D1 "RISC-V has no literal call" against research 5.1 (patching the pair `auipc` / `jalr` is natural). RISC-V keeps D2's veneer until
   something is compiled for it.
9. No manifest exported `kw_thread_notify()` and `kw_thread_notify_wait()` (call-cost 6). Lines in group `kernel`.
10. `KW_CFG_USER_KSTACK_SIZE` 768 overflowed silently with files (call-cost 7). A guard below that stack is part of the isolation package, with a test that overflows it (13:25;
    `posix-isolation.md` D25, U15).
11. The order asks for shorter calls from modules; the real copy of a one-jump function makes exactly that call 12 cycles longer on M0 than
    today's module (40 against 28). Decision: the real copy, because one module file must run with and without isolation and no program is to
    depend on a class table (2.2); N5 confirms it (13:25).
12. BC D11 rejected "no mutex" for serial writes ("a thread's write is atomic"). Decision: one piece up to 16 bytes, the mutex only for a writer
    that must wait (6.1); N4, accepted: 13:25.
13. Point 2 of the order ("no second table") against the storage table of the partition layer (BC, R-DT-2). The table goes (6.3).
14. `KW_CFG_WDT_NOWAYOUT` acted only in the file close and in the stop ioctl, which the order removes. It moves into `kw_wdt_stop()` (2.2).
15. BC D5 makes the bus lock the only lock of the SPI NOR driver; a bus without lock for its owner (the first form of 6.2) contradicts it.
    Decision: D5 stands, the claim is withdrawn.

## 14. Derived chips and boards (FRAME 8a)

Nothing here names a chip. A derivative changes this area through its devicetree and its options only: more or other drivers (each device carries
its own table), a class that disappears (its groups and budget rows go with it), one core instead of several (inline locks, its own budget
rows), another CPU kind (module files are per kind). Tests: (1) `tests/drivers/serial/derived/`: a base board with one UART driver and a
derivative whose second port has another driver, the same C files: every port reaches its own driver. (2) The key files of `emu_m0` and
`emu_m0_s` are equal in all common names, and one program file built for `emu_m0` loads and runs on both. (3) `ref_m3_s` (no watchdog, no DMA,
the other eMMC host): an image with `EXPORTS ALL` builds without an edit and has no group `watchdog`; `kwmod.py check` refuses, at build time, a
module that imports `kw_wdt_feed`. (4) `tests/emu/paths` on `emu_m0_s` and `emu_m0`. (5) A derivative with another serial ring size: a
serial driver module built for the base (`KW_CFG_SERIAL_RX_RING=0`) is refused at load by the derivative's firmware (ring 64), because the
class part is in the registration key (3.3, 4.4). (6) SPI NOR beside a second device on the bus (base) and alone on it (derivative): the same
driver file, the same results and budget rows; nothing in 6.2 counts the devices of a bus. (7) A board whose console UART waits for a loadable
driver (IP-4): `posix-isolation.md` 6.1, P28.

## 15. Needs confirmation, open

N1, N3, N4 and N5 are decided (`decisions/shared.md` 21, entry 13:25); the questions stay here with their answers.

- **N1 (accepted, 13:25):** point 7 of the order is met by literals, not by patching `BL`: +1 cycle on M0 and +2 on M3 against 0, for no
  loader code and no limit of reach (3.1). TL3b goes ahead.
- **N2 (hardware owner):** wait states of code RAM and data RAM, where modules are placed, whether the M7 has the BTAC and caches; the cost of
  an indirect branch on the M7 (DWT cycle counter on the first board).
- **N3 (accepted, 13:25):** the alias table is the way a module finds a device, as `device_get_binding()` in Zephyr; no path and no POSIX call uses it.
  **N4 (accepted, 13:25):** serial writes of two threads to one port may mix at borders of 16 bytes (bus-class D11 had made every write atomic under a
  mutex); a writer that needs more takes a mutex of its own, and the documentation of `kw_serial_write()` says so.
- **N5 (decided, 13:25: the real copy; the owner is told):** a one-jump class call from a module on M0: 40 cycles as designed (real copy in C; one module file with and without
  isolation); about 31 with hand-written copies (an offset constant per operation); 26 with the table access compiled into the module (the
  module then depends on the class table and differs under isolation). Today: 28. Built in: 26 (2.2).
- Open: every "expected" value of section 10 is a model or a sum of parts, and the first implementation of a path sets the number. Nothing ran
  on M3, M7 or RISC-V. `kw_mutex_*` stays as it is unless K5 passes its proof (7). Not run as code: `kw_spi_transfer_held()`, the branch of the partition layer, the holds, the class purges, `kw_fs_purge()`, the
  new rule of `stubs` / `pack` and the command `table`; the serial transmit path ran as an interleaving model only. The functions of 2.4 are declared here and designed in their areas.
