# Decision record `dt-driver-model`: devicetree generator, driver model, register access, interrupt and DMA-mapping helpers

Read `shared.md` first (sections 4, 7, 8, 11, 13, 14, 16 bind this area). S, F, R =
`proposals/dt-driver-model-{small,faithful,robust}.md`; "cmp" =
`briefs/compare-dt-driver-model.md`; X1..X7 = its defect list. **Base: R**: the only proposal with a
working, tested generator (2,266 lines, 16 tests, 93 pinned messages), a driver core checked by
3,979 host checks and fault sweeps, written race arguments, and real Cortex-M0 runs with interrupts.
EXP in R = `design/tmp-dt-driver-model-robust/` (prototype sources: `gen`, `core`, `sim`, `include`,
`test`, `emu`). Price accepted: firmware share 2,966 / 2,970 B in R, 3,075 / 3,063 B measured after the
design review (range unload, always-on, lock and wait repairs; design document, section 7), against S's 1,775 B (1.0 % of a
128 KB code RAM), bought for: a driver never touches a line, a state or a lock of the core;
providers are checked at probe, resume and unregister; no macro in drivers. BL0 is not affected
(no core there; this record brings R's BL0 from 718 to the 644 B of S and F, see 3.11, 3.14, 3.17).

Section index of R: files R:352-440; DTS subset R:444-568; classes and bindings R:570-713;
command line and outputs R:715-755; generated sample R:756-1340, BL0 sample R:1342-1502; CMake
R:1504-1572; C interfaces R:1574-1942; `reg.h` R:1944-2079; `drv_os.h` R:2081-2183; `dma_map.h`
R:2185-2271; special registers R:2273-2475; class pattern R:2477-2704; host simulation R:2706-3082;
`blockdev.h` R:3084-3119; driver rules R:3121-3163; generator algorithm R:3167-3303; driver core
R:3305-3908; races R:3910-3987; waits R:3989-4140; dispatch and idle guard R:4142-4162; bus
R:4164-4210; DMA with cache R:4212-4256; options R:4304-4329; tests R:4331-4504; sizes R:4506-4589.

## 1. Decisions, in the order of the comparison matrix

### 3.1 Generator and its strictness
Choice: R's tool `scripts/kwdtgen.py` + `scripts/kwdt/` (split R:357-376), sub-commands `board`,
`bindings`, `check`; R's strict rules (misspelt compatible, enabled child of a disabled parent,
overlapping `reg`, provider of the wrong class, two users of one line: errors; console made early
with its providers). Described hardware without a driver gets a binding with `"driver": null`
(R:80-83). Changes to R:
1. **Exclusive groups** (gap 1, [USER] "the board picks ONE"): new binding key `"exclusive":
   "<group>"`. Two enabled nodes whose bindings name different drivers of one group are an error:
   `<file>:<line>: error: board enables both '<a>' and '<b>' (exclusive group '<g>'): enable only
   one`. Both Synopsys host bindings carry `"exclusive": "emmc-host"`. `status` stays the selector.
2. **Member types from F** (F:1903-1931, evaluation F:3618-3658), in R's field grammar:
   `{"name": n, "type": "u8-array" | "u16-array" | "u32-array", "prop": p, "optional": bool}` ->
   member `const uint8_t * / uint16_t * / uint32_t *`, value = address of a generated
   `static const` array, `NULL` when empty; `{"name": n, "type": "count", "of": m}` -> `uint16_t`,
   number of elements of member `m` (array or children); `{"name": n, "type": "children",
   "fields": [...]}` -> member `const struct <driver>_<n>_row *`, one row per enabled child node,
   sorted by unit address; the row fields use the scalar field types of R (no nested children,
   no `res`). The row struct is declared in the generated `kw/dtcfg/<driver>.h`, members sorted wide
   to narrow like the config struct, and its text enters the layout signature of the id. This is
   what describes gate / divider / mux clock rows (FRAME section 4).
3. Ids: `id32()` of `shared.md` 8 replaces FNV-1a.
4. Bindings are read from `dts/bindings/` (`classes.json` there, one file
   `dts/bindings/<class>/<driver>.json`; the `"class"` key must equal the directory name);
   `"sources"` are relative to `${KW_ROOT}/drivers`; class-core `sources` of `classes.json` too.
5. New output `devicetree_facts.h`, no `devicetree_generated.ld`; fact names of `shared.md` 9-11
   and 14. `/chosen` properties read for facts: `kw,rom`, `kw,code-ram`, `kw,data-ram`,
   `kw,shared-ram` (optional), each a phandle to a memory node; `kw,bl1-ram-size`, `kw,irq-lines`
   (cells). Root property `kw,placeholder;` -> `KW_DT_PLACEHOLDER 1`.
6. A node labelled `ipi` (binding `"driver": null`) must have the numerically largest priority of
   all lines of the board, else an error (`shared.md` 11).
7. `--irq-prio-min` is no longer an argument; the generator emits `KW_DT_IRQ_PRIO_MIN`.
8. Node property `kw,always-on;` (3.18).
9. Kernel-less output (3.11): bring-up functions `kw_dt_init_<root label>()`, `kw_dt_init_all()`,
   `kw_dt_failed`; partition `#define`s (3.17).
Reason for R over F's reference tool: F accepts a misspelt compatible (the console vanishes with
exit 0) and a wrong provider class. S has no generator.

### 3.2 Config struct and binding place
Choice: the generator declares `struct <driver>_cfg` from the binding in
`kw/dtcfg/<driver>.h`, members sorted wide to narrow (R:677-713); bindings under `dts/bindings`
(change 4). Reason: "member forgotten in the binding is silently zero" cannot occur, the layout is
a function of the binding (needed for the id), no 82 check lines in the generated C. The module
SDK ships the generated headers.

### 3.3 Config contents, references to clock, bus, DMA
Choice: R: head `struct kw_res { base; clk }` (the driver never sees its line number); clock
reference `struct kw_clk_ref { const struct kw_device *dev; uint32_t id; }`, `dev == NULL`: `id` is
the rate of a fixed clock (the only form in which `kw_clk_get_rate()` is right for a device fed by
an oscillator); bus and DMA as device pointer + integer members with the class verified. S's 1-byte
handle (40 B of configs and about 10 B per call site less) is not taken: it needs its own table
machinery and gives rate 0 for fixed clocks.

### 3.4 `struct kw_driver`, meaning of `init`
Choice: R's struct unchanged (R:1680-1709, 52 B): `init` (once per driver), `open`, `close`,
`read`, `write`, `ioctl`, `exit`, `probe`, `remove`, `suspend`, `resume`, `isr`, `class_ops`.
The six callbacks the owner listed are slots of the driver object and never NULL in a registered
driver (defaults `kw_drv_init_ok`, `kw_drv_open_ok`, `kw_drv_*_nosup`, R:1711-1716, 26 B);
`table_ok()` checks a module's object and the first `mandatory-ops` class operations. Hardware
bring-up is `<driver>_hw_init()`, called from `probe` and from the generated bring-up of
kernel-less images. Reason: literal match of the [USER] callback list with its Linux meaning; S's
`fops` table would save 16 B per driver (160 B for ten) by moving five mandatory callbacks out of
the driver object.

### 3.5 Device object, state, identity
Choice: R (R:1717-1741): const `struct kw_device { drv, cfg, data, state }` 16 B + pointer table,
`struct kw_devstate` 4 B RAM with six states and ONE reference count, named symbols
`kw_dev_<label>`; a device waiting for a loadable driver is the same struct in RAM with
`drv == NULL`. Kernel-less device objects are 8 B. `/dev` names from `/aliases` with a class
number; `kw_dev_find_class()` refuses a device of the wrong class.

### 3.6 Open file object and file calls
Choice: R: `struct kw_ofile` 16 B (device, position, flags set by the core, driver-private
pointer, owner, refs); `kw_dev_open / close / read / write / ioctl` are functions that return
`KW_EINVAL` for a closed file and `KW_ENODEV` for a device that is not ready (R:3389-3460,
42 / 88 B for the ready test). The POSIX area uses this object as its open-file entry.

### 3.7 Provider readiness
Choice: R's edge list (1 B per device + 1 B per edge, at most 254 devices), enforced at probe,
resume and unregister (88 / 80 B). A consumer of a failed provider gets `KW_ENODEV` without a call.

### 3.8 Core locking and sequences
Choice: R: spinlock for counters and state, no lock held in callbacks, a second sequence
(boot / register / unregister / suspend) running at once gets `KW_EBUSY`. **Repair X1** at
R:3479-3492: `core_enter()` sets the flag only when it was clear (`if (!busy) core_busy = 1;`
under the lock, +8 / +4 B); the sentence R:3915-3918 is then true and stays.

### 3.9 Interrupts
Choice: R's chain, whole: `isr` slot, `kw_irq_dev[line]` (1 B per line), `kw_irq_dispatch(line)`
(R:1807-1822, R:4142-4162), lines switched only by the core (180 / 196 B), idle guard. The
architecture side is `shared.md` 11 and arch-locks 3.13; in `kw/drv_arch.h` (R:1908-1942)
`kw_arch_udelay` is replaced by `kw_arch_busy_wait`. The generator places nothing in a vector
table. Shared lines stay an error. Consequence kept from R: inside `probe`, `resume`, `remove`
every wait polls (a long eMMC bring-up busy-waits in the booting thread).

### 3.10 Loadable drivers
Choice: R: `int kw_driver_register(const struct kw_driver *drv, uint32_t compat)`,
`int kw_driver_unregister(const struct kw_driver *drv)` (R:3760-3880); the firmware's binding
reserves the driver's RAM (`"data-words"`), so the same source is built in or loaded; a module
only drives hardware the firmware's devicetree describes; id text = compatible + config layout +
class + data words + ABI tag. Option `KW_CFG_DRIVER_MODULES` (default = `KW_CFG_MODULES`),
560 / 532 B. `-DKW_MODULE` is not used anywhere (flag `KW_MODULE_BUILD`).
Contract with the modules area (its M6): every class core with an ops table also defines, under
`#if KW_CFG_DRIVER_MODULES`, `int kw_<class>_driver_register(const struct kw_driver *drv, uint32_t
compat) { return kw_driver_register(drv, compat); }` and exports it with the manifest line
`kw_<class>_driver_register uses=kw_<class>_ops`; a loadable driver of a class registers through
that function (a driver of class `none` through `kw_driver_register`). The import key then
changes with `struct kw_driver` or with that class's ops table and with nothing else.
NEW for the unload protocol (`shared.md` 16), in `drivers/core/kw_device.c`:
```
int kw_driver_unregister_range(const void *lo, const void *hi)
    if core_enter() fails: return KW_EBUSY
    D = RAM devices d with lo <= (void *)d->drv < hi           /* bound to a driver of the range */
    for d in D:                                                /* pass 1: check, change nothing */
        if d->state->refs != 0, or d is neither READY nor FAILED (a suspended device: resume first): busy
        for each device c with an edge c -> d:
            if c not in D and c is still bound to a driver (c->drv != NULL), whatever its state: busy
                                    /* amended 2026-12-24: R4 wins; a FAILED consumer still gets remove() */
    if busy: core_leave(); return KW_EBUSY
    for d in D, in reverse probe order:                        /* pass 2 */
        the unbind steps of kw_driver_unregister() for one device (STOPPING, lines off,
        kw_arch_irq_sync, remove(), UNBOUND, drv = NULL)
    for each distinct driver object seen in D: call its exit slot if not NULL
    core_leave(); return KW_OK
```
A later `kw_driver_unregister()` from the module's own `exit()` finds no bound device and returns
`KW_ENODEV`, which `exit()` ignores. The registry never needs an `int exit()`.

### 3.11 Images without a kernel
Choice: rule set of `shared.md` 13; generator part R:3203-3216 (roots, closure, `"boot-safe"`,
one driver per class other than `none`). Class name binding: **F's explicit wrappers**
(F:1695-1724), not R's `KW_CLASS_FN` macro (with it a driver cannot call its own operation by its
own name in the kernel-less build) and not S's assembler-name macro. Pattern, to replace the macro
in R:2477-2704:
```c
static int spi_nor_read(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len) { ... }
#if KW_CFG_DRIVER_MODEL
static const struct kw_flash_ops spi_nor_flash_ops = { .read = spi_nor_read, ... };
#else   /* the one driver of class "flash" in this image */
int kw_flash_read(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len)
{ return spi_nor_read(dev, off, buf, len); }
#endif
```
(0 bytes: the static function is inlined into its wrapper; measured equal BL0 sizes for this
pattern.) Classes `flash`, `mmc`, `block` stay separate. Bring-up: `kw_dt_init_<root>()` calls
`<driver>_hw_init(&kw_dev_<x>)` for the closure of that root in dependency order, stops at the
first error and stores the device in `kw_dt_failed`.

### 3.12 Waiting for the interrupt; locks in drivers
Choice: R's `struct kw_drv_wait` (R:2122-2183, algorithm R:3989-4140): 8 B per wait (1 B
kernel-less), blocks on thread notification bit 31 when the scheduler runs and the device's lines
are on (`KW_DEV_F_IRQ`), polls the handler otherwise, `prepare()` re-arms (no stale completion),
one last look after a time-out (counted in `kw_drv_irq_missed`), rule "stop the operation and clear
its cause after `KW_ETIMEOUT`". `kw/drv_os.h` gives drivers a mutex and a spinlock for data shared
with the handler. S's event (X3) and F's completion (X4) are not taken. Kernel needs: bit c of
`kw_cores_online()` clear until core c schedules and `kw_core_id()` in boot context (amended 2026-12-24: the
boot core starts the secondary cores before it schedules itself, so the test `== 0` made it block), bit 31
reserved (`shared.md` 12). Amended as well: `kw_drv_mutex_lock()` returns `int` and `kw_drv_wait()` may return
`KW_EISR` (arch-locks 3.18 (c)); the handler holds the driver's spinlock from before it reads the cause until
after `kw_drv_wake()`, and the clean-up after a time-out runs under that lock; on several cores `kw_drv_wake()`
ends with `done = 2` and the wait does not return `KW_OK` before it.
Because R's last look may run the handler in a thread while the interrupt core runs it, the driver
rule "handler state under the driver's spinlock" (R:3964-3971) is rule text of R:3121-3163.

### 3.13 Busy waits
Choice: steps of 1 us through `kw_arch_busy_wait()` ("at least", `shared.md` 17); on the host the
call advances the bus's virtual clock.

### 3.14 `kw/reg.h`
Choice: R's header (R:1944-2079): `kw_reg_read32(addr)`, `kw_reg_write32(addr, value)`, update
masks `value`, FIFO helpers for any alignment, numbers not struct overlays. Changes: (X7)
`KW_FIELD_PREP` / `KW_FIELD_GET` are replaced by S's forms (S:938-945), the only ones valid in
static initialisers, `_Static_assert` and `case` labels on gcc that also reject a variable mask;
`KW_FIELD_MAX`, `KW_FIELD_FIT`, `KW_REG_FIELD_SET32` stay. Poll: three functions
`kw_reg_poll8 / 16 / 32(addr, mask, value, timeout_us)` of 40 B each (measured; 48 B for 16 bits on
Cortex-M3), linked only when used,
instead of one 66-byte function for all widths (this and 3.17 remove R's BL0 surplus).

### 3.15 Host bus and models
Choice: R (R:2706-3082, bus R:4164-4210, register file R:4271-4302): regions attached by the
test with `KW_DT_<X>_REG_BASE/SIZE`, level interrupts with storm limit 1000, virtual time with
`tick()` per model, fault hooks, DMA shadow copies with poisoning, one-thread kernel stand-in that
reports blocking under a spinlock, the same C model object under `kwemu` through `ctypes`
(R:4258-4270). Switch `KW_CFG_SIM_BUS` (pinned to 1 by kind `host`).
NEW (gap 3, bus-master models for PL080 / DMA-330 / DMA-250), in `arch/sim/kw_sim_bus.h`; `env` is
the pointer a model's callbacks already receive:
```c
/* Only from a model's tick() callback, never from read() / write(). addr is a bus address: a
 * live DMA mapping or a register of ANOTHER model; a model reached this way must not master the
 * bus itself (the nested access is counted as a violation and reads 0). KW_OK or KW_EINVAL. */
int  kw_sim_bus_master_read(void *env, uint32_t addr, uint32_t width, uint32_t *value);
int  kw_sim_bus_master_write(void *env, uint32_t addr, uint32_t width, uint32_t value);
/* Request lines between models (peripheral -> DMA controller): 64 level lines per bus. */
void kw_sim_req_set(void *env, uint32_t req, int level);
int  kw_sim_req_get(void *env, uint32_t req);
```
The `kwemu` glue (`tests/emu/kwsim.py`) provides the same four services. The DMA area writes the
models; a mutex is added to the bus state R:4207-4210 names as unprotected.

### 3.16 DMA mapping
Choice: R's interface with `const` buffers and F's two sync calls (`dir` type and constants as R):
```c
int  kw_dma_map(const void *buf, uint32_t len, <dir> dir, uint32_t *bus);  /* KW_OK, KW_EINVAL */
void kw_dma_unmap(const void *buf, uint32_t len, <dir> dir, uint32_t bus);
void kw_dma_sync_for_device(uint32_t bus, uint32_t len, <dir> dir); /* CPU finished writing a buffer that stays mapped */
void kw_dma_sync_for_cpu(uint32_t bus, uint32_t len, <dir> dir);    /* before the CPU reads a buffer that stays mapped */
```
- **Repair X2**: all four contain `kw_barrier()` (compiler barrier) and `kw_arch_mb()` (inline:
  `dmb` 4 B on every Arm core, `fence` on RISC-V) in every build, identity builds included; the
  sentences R:2074-2076 and R:2238-2249 that say no barrier is needed are deleted. Semantics text:
  F:1177-1298; rules R:2260-2271.
- Alignment: `KW_EINVAL` for a buffer or length that is not a multiple of
  `KW_CFG_DMA_CACHE_LINE` (default `KW_ARCH_CACHE_LINE`: 32 on Cortex-M7 with caches, else 4), on
  the target and on the host with the target's rule (R); a refused buffer takes the driver's bounce
  path.
- Order rule (gap 2): write descriptors and data, then `kw_dma_map()` or
  `kw_dma_sync_for_device()`, then the register write that starts the transfer; tables that stay
  mapped (PL080 lists, ADMA) use the sync calls around every change.
- Data cache with more than one core: `#error` (R). Cache code R:4212-4256 through
  `kw_arch_dcache_clean / invalidate`. Host: 16 slots from 0x80000000, 16 MiB apart (R:4196-4206).

### 3.17 Storage types, partitions, read-only images
Choice: `kw_blockdev_t`, `kw_ramdisk_init()`, `kw_spinor_init()` keep their public API; the type
moves unchanged to `kw/blockdev.h` (R:3084-3119), existing tests compile unchanged (FRAME).
`kw_blockdev_from_partition()` (adapter from a partition of a `flash` or `mmc` device) belongs to
the storage area (F:4845-4848); it returns `KW_EINVAL` when the partition exceeds the capacity the
device reports. Partition row: R's 12 B + `kw_storage[]`. Changes: in every image the generator
also emits `#define KW_DT_PART_<LABEL>_START`, `_SIZE` (partition units), `_AREA` (0 / 1 / 2) and
`_INDEX`; boot code uses the defines, so the unused table is collected (R's 48 B in BL0 vanish).
`_INDEX` is the number the board file gives the partition with the required property `kw,index`
(amended 2026-12-24: a position in the text changes with the next release of the board file and on a
derived board, while BL0 is frozen); the row has it as member `index`, and `_DEVICE` and `_CLASS` name the
storage device. Hand-overs between images use INDEX, never an enumerator. The generator checks
partitions against the `size` of a flash node when present. Read-only images: without the model
nothing is paid; with the model a write operation is compiled out by hand and its slot is NULL.

### 3.18 Power management
Choice: R (R:3690-3733, 204 / 220 B): suspend backwards, resume forwards, a refusal is undone;
`resume == NULL`: nothing, the core turns the lines on; a consumer of a provider that failed at
resume fails with `KW_ENODEV`. NEW (gap 11): node property `kw,always-on;` -> the generator emits
`const uint8_t kw_dev_cflags[]` (1 B per device, only when some node has the property) with bit 0
= always on; `kw_pm_suspend()` skips such a device and every provider it needs. Who calls
`kw_pm_suspend()` is application policy; the core has no timer for it.

### 3.19 Error codes and ioctl groups
Choice: `kw/kw_err.h` (R:1579-1609) with the numbers of `shared.md` 7. ioctl numbers in the Linux
bit layout with pointer-free fixed-width arguments (S:1404-1436); groups: one letter per class as
R (with `'F'` flash and `'K'` common storage: geometry, sync).

### 3.20 CMake and names
`shared.md` 14. Overlays are preprocessed with the board as one input (R). Compatible ids for the
SDK are in `kw/dtcfg/<driver>.h` (R).

### 3.21 Images without devices
Choice: R (R:332-344): the generator runs without a board file and writes empty tables (32 B);
kernel start-up and interrupt entry need no `#if`.

### 3.22 CPU special registers
Choice: R's header (R:2273-2475): written-out accessors, `primask_save()`, `basepri_raise()`, ISB
inside `control_set()`, compiler macros as guards; no BASEPRI / FAULTMASK on ARMv6-M; RISC-V by
register name, not compiled.

## 2. Defect list

| # | Decision |
|---|---|
| X1 | 3.8 repair |
| X2 | 3.16 repair |
| X3, X6 | S's event and interrupt slot are not taken |
| X4, X5 | F's completion and register path are not taken |
| X7 | 3.14 |

## 3. Gaps closed

1. One eMMC host: 3.1 change 1.
2. DMA barriers and order: 3.16.
3. Bus-master models: 3.15.
4. Lines of non-drivers, target core: `shared.md` 11 (`"driver": null` nodes; one interrupt core).
5. Unload protocol: `shared.md` 16, 3.10.
6. Hash and error numbers: `shared.md` 7, 8.
7. Clock tree: member types of 3.1 change 2 for gate / divider / mux rows; `#clock-cells = <0>`
   providers give `id` 0; fixed oscillator rate through `kw_clk_ref` with `dev == NULL`; pointer +
   id, no handle. The clock area defines the row fields.
8. Driver core on the real kernel and on several cores: test R:4408-4419 is mandatory in step F5,
   on 1, 2 and 4 cores, plus the two-thread sequence race of X1 as a regression test.
9. Time: `shared.md` 17.
10. I/O on a suspended or failed device through class calls: rule 6 of R:3142-3147 stays a review
    rule; in addition every class core's inline wrapper is preceded, in debug builds
    (`KW_CFG_DRIVER_DEBUG=1`, default 0), by a check that the device is `KW_DEV_READY`, and the
    host tests run with it on.
11. Suspend policy: 3.18.
12. BL0 with two media: 3.11 (separate classes; `kw_dt_init_<root>()` per medium; `kw_dt_failed`).
13. Partitions: 3.17.
14. `KW_DT_NUM_IRQS`, CMake names, owner: `shared.md` 11, 14.
15. dtc acceptance of the subset and everything RISC-V: unverified; listed in the final document.

## 4. Options of this area (R:4304-4329 with these values)

`KW_CFG_DRIVER_MODEL` (1; pinned 0 by `bl0`, `bl1`), `KW_CFG_DRIVER_MODULES` (default
`KW_CFG_MODULES`), `KW_CFG_SIM_BUS` (0; pinned 1 by `host`), `KW_CFG_DMA_CACHE_LINE` (default
`KW_ARCH_CACHE_LINE`, or 4), `KW_CFG_DRIVER_DEBUG` (0), `KW_CFG_IRQ_CORE` (arch block).

## 5. Source map and work order

| Design section | Take from | Apply |
|---|---|---|
| Files | R:352-440 | paths of `shared.md` 3 (bindings, `soc/<soc>/soc.dtsi`) |
| DTS subset, messages | R:444-568 | 3.1 |
| Bindings, classes | R:570-713 | 3.1 changes 1, 2, 4 |
| Generated files, samples | R:756-1502 | facts file, partition defines, bring-up names |
| `device.h`, core | R:1574-1942, R:3305-3908, invariants and races R:3910-3987 | X1, 3.10 |
| Register library | R:1944-2079 + S:938-945 | 3.14 |
| Waiting, locks | R:2081-2183, R:3989-4140 | - |
| DMA mapping | R:2185-2271, R:4212-4256, text F:1177-1298 | 3.16 |
| Class pattern | R:2477-2704 | wrappers of 3.11 |
| Host simulation | R:2706-3082, R:4164-4302 | 3.15 |
| Driver rules | R:3121-3163 | - |
| Tests | R:4331-4504 (sweeps, stand-in, emulator, lint); SMP and module cases F:4591-4603 | gap 8 |
| Sizes | R:4506-4589 and cmp 0.2, 0.3 | quote the judge's equal-driver BL0 numbers, not the three headline numbers |
Work packages: R:4656-4677 inside steps F3 (generator, headers, bus) and F5 (core on the kernel)
of `shared.md` 19. The driver lint (R:4457-4472) is written in F5, not later.

## 6. Needs confirmation (default in brackets)

1. Is the driver model's price acceptable (about 3.1 KB of firmware code for core, tables and
   driver objects of an 11-device board, against 1.8 KB for the smallest proposal)? [yes.]
2. Are the six mandatory callbacks wanted as slots of every driver object (20 B per driver more
   than one shared table per class)? [yes, as listed by the owner.]
3. "The board picks ONE eMMC host" by `status = "okay"` in the board file, with the generator
   refusing both? [yes.]
4. Do device interrupts all go to one core? Are interrupt lines ever shared by two devices?
   [one core; no shared lines.]
5. Clock controller, reset controller and the UART / I2C / SPI / SPMI IPs. [bus layers and host
   models only.]
6. Which devices must stay awake in suspend? [those marked `kw,always-on`.]
7. Is busy-waiting during a device's probe acceptable (long eMMC bring-up at boot)? [yes.]
8. Does the DMA-capable RAM need cache-line aligned buffers on the real part? [only on M7 with the
   D-cache on, one core.]

## 7. Amendments of the design review (2026-12-24)

The design document `design/dt-driver-model.md` (1.2 open points, 1.3 findings DT-01 to DT-23) is the complete text; this is the
list of what it changed or added against sections 1 to 6 above. Changed in place above: 3.10 (who makes an unload busy), 3.12
(kernel needs, lock and wake rules), 3.14 (size of the poll functions), 3.17 (partition INDEX), the price in the head.

- 3.1: references are resolved on the merged tree (a deleted or overridden reference is no error); an enabled node without
  `compatible` is an error unless structural; all `interrupts` resolve to the ONE interrupt controller of the CPU, known by its
  compatible, which states its number of levels (`arm,num-irq-priority-bits` set by `soc.dtsi`, `riscv,max-priority`); a cascaded
  controller is an error; `soc.dtsi` includes the core file and has `/cpus`; `KW_DT_NUM_IRQS` does not count the node `ipi`; new
  facts `KW_DT_NUM_HW_IRQS`, `KW_DT_IRQ_PRIO_LEVELS`; a missing row child gives an empty row; new field source `by-compatible`;
  binding directories of roots outside the tree with their own `drivers/`; derived chips and boards (FRAME 8a) with errata as flag
  properties.
- 3.9: the idle guard counts per line; a line of a `"driver": null` node other than `ipi` is served through `kw_soc_irq()`; when
  the controller refuses a line after a successful `probe()` the core calls `remove()`; `KW_CFG_IRQ_CORE` must be 0 on a board
  with early devices.
- 3.10: the data reserved for a loadable driver is aligned to `KW_DEV_DATA_ALIGN` (8, or the DMA cache line), and the module
  checks size and alignment.
- 3.11: a device in the closure of several roots is brought up once (generated once-function).
- 3.15: the interrupt controller of the host (lines, latch, enables, delay) is defined by `kw_sim_bus.c` alone.
- Gap 10: the debug form of the class wrappers is not used in module builds, so no export is needed.
- Driver rules: a driver with a lock or a wait has `suspend` and `remove` that take the lock; no chip or board name in a driver.
- Lint: sub-command `kwdtgen.py lint`; new rules `wake-lock`, `lock-callbacks`.
- 4: `KW_CFG_DMA_CACHE_LINE` defaults to 32 with `KW_CFG_ARM_CACHE` and `KW_CFG_ARM_DCACHE`, else 4.
- 6: new questions 14 to 18 of the design document (byte stores, one image for several silicon revisions, lines without a
  driver, cascaded controllers, number of priority bits).
