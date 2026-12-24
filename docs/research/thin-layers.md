# Thin layers: what a call through the layers costs, and how to make it short

Research for the order of the owner of 2026-12-24, about 11:00 (POSIX is heavy, calls from an application into subsystems, kernel and drivers cost too
much, function pointers break the pipeline; loadable modules and the management of exported symbols are affected, too).

Tags: **[V]** read in the source named (section 9). **[S]** secondary source, not Arm. **[T]** measured here (section 8). **[E]** computed from [T] or [V]
values. **[A]** my analysis. **[M]** from memory. **UNKNOWN** looked for, not found.
All cycles are for zero wait states. Programs, one command to repeat everything: `design/tmp-thin/tech/run_all.sh` (42 s, one process).

## 0. Result

1. **The function pointer is the small part.** On a Cortex-M0 `dev->drv->class_ops->put(dev, v)` costs **5 cycles** more than a direct call; on M3 6. What
   costs is around it: a wrapper that the compiler did not inline 13, the state checks of a file call 12 (`-O2`) to 36 (`-Os`, helper not inlined), each spinlock pair 19 (one core) to 247
   (4 cores, software lock), an uncontended mutex **194 to 686** cycles [T].
2. Order of worth, M0, one core [T, E]: mutex per call (194 -> about 90) > descriptor lookup with two locks (148 -> 43) > checks in `kw_dev_write()`
   (52 -> 3) > import veneer of a module (18 -> 1) > not inlined class wrapper (13 -> 0) > function pointer (5 -> 0).
3. **GCC cannot turn a wrapper into a jump on ARMv6-M** (M0, M0+), at any `-O`. Every layer that only passes its arguments on costs 13 cycles, 8 B of
   code and 8 B of stack there. On ARMv7-M it becomes one `B.W`. So on M0 a layer must be inlined, be an alias, or go away.
4. **`static inline` is not enough at `-Os`:** with several callers in one file GCC makes one out-of-line copy (9 callers: all through the copy). Class wrappers and
   one-core spinlocks need `always_inline`.
5. **Direct binding by a generated header of plain `#define` lines** (one driver serves the class on this board) is the fastest form that keeps drivers as
   separate files, and the smallest: 264 B against 328 B in the model. The generator decides per board; a derived board with a second driver or a
   loadable driver falls back to the table without an edit. Tested with 5 boards.
6. **Modules: compile them with `-mlong-calls`** (address in the caller's literal pool, `BLX`). Compared with the designed veneer: +1 instead of +18 cycles
   on M0, +2 instead of +5 on M3; over 9 real drivers and samples 37 % less RAM for imports on M0 and 15 % on M3, and smaller files on M0. The loader's
   fix-up engine stays **byte for byte the same**. Run end to end on kwemu, module in code RAM and in data RAM. This reopens D1 / D2 of
   `modules-symbols.md`.
7. Calls patched in place (`BL`) save 1 to 2 more cycles and all import RAM, but need 216 to 226 B more loader and work only where the module lies within 16 MB of
   the firmware. Not worth it.
8. **Exports:** the export list must never contain a driver's own function (`xa_put`); modules reach classes through the operations table, which needs no import at
   all (+5 cycles). Direct binding is private to an image. The ABI digest has to be taken from the module's view of the headers, else two derived boards
   with a different number of drivers refuse each other's modules (section 6).
9. **`-O2` for hot files does not pay on M0** (slower than `-Os` and 25 % larger); making the lock visible to the caller (inline, or LTO) does: semaphore pair 133 -> 78
   cycles and smaller. `flatten` on real kernel functions explodes: 422 -> 8,592 B.

## 1. Facts from the manuals

### 1.1 Cycles

| | M0 [V M0TRM T3-1] | M0+ [V M0PTRM T3-1] | M3 [V M3TRM T3-1], M4 [V M4TRM 3.3] | M7 |
|---|---|---|---|---|
| `BL label` | 4 | 3 | 1 + P | no cycle table exists |
| `BLX Rm`, `BX Rm` | 3 | 2 | 1 + P | in the M7TRM |
| `B label`; conditional | 3; 3 taken, 1 not | 2; 2, 1 | 1 + P; 1 + P, 1 | |
| `MOV PC, Rm` | 3 | 2 | 1 + P | |
| `LDR PC, [..]` | does not exist | does not exist | 2 + P, "at least five cycles" (3.3.2) | |
| `PUSH` of N | 1 + N | 1 + N | 1 + N | |
| `POP {.., PC}`, N with PC | 4 + N | 3 + N | 1 + N + P | |
| `LDR` | 2 | 2 (1 on the I/O port) | 2; 1 behind another load or store whose result it does not need | |
| `STR` immediate | 2 | 2 or 1 | 1 | |
| `MRS`, `MSR` | 4 | 3 | 1 or 2 | |
| `DMB`, `ISB` | 4 | 3 | 1 + B; B >= 0 for DMB, >= P for ISB | |

P = pipeline refill, "ranges from 1 to 3 depending on the alignment and width of the target instruction, and whether the processor manages to speculate the
address early" [V M3TRM 3.3.1]. M3 columns below are therefore ranges: P = 1 everywhere to P = 3 everywhere.

**Code in data RAM on M3 / M4** [V M4TRM 2.3.1, "Pipelined instruction fetches"]: fetches from 0x20000000 up go over the system bus, are registered, take two cycles, and
back-to-back fetches are not possible; "Performance critical code must run from the ICode interface". So a module in data RAM runs slower as a whole, whatever
its imports look like. M0 has one bus and no such rule [V M0TRM 3.4].

### 1.2 Cortex-M7

- Six stages, in order, two instructions per cycle [V M7DS]; 64-bit fetch; 4 x 64-bit prefetch queue; a BTAC "for single-cycle turn-around of branch predictor state
  and target address", a static predictor "when no BTAC is specified" (it is an option of the chip) [V M7TRM 1.2.2]. Prediction cannot be switched off (CCR.BP reads as one)
  [V M7TRM 4.1 note], but `ACTLR.DISBTACREAD` (bit 13) and `DISBTACALLOC` (bit 14) exist, for a measurement [V M7TRM T3-3].
- Only *direct* branches are named as resolved early, "in the decoder and first execution stages" [V M7TRM 1.2.2]. `ACTLR` treats "direct branches",
  "indirect branches, but not loads to PC" and "loads to PC" as three classes for dual issue [V M7TRM T3-3].
- **UNKNOWN: the cost of a wrong prediction**, and whether the BTAC keeps targets of indirect branches. The M7TRM has neither number. [S SEMI] reports 64 entries, 16 ways,
  and two late stages of branch resolution. Plan with "a predicted call is free, a first or changed indirect call costs a refill of a 6-stage pipeline", and
  measure with `DWT_CYCCNT` on the first board.
- A loaded value used as the next address costs about 3 cycles instead of 1 [S QUIN, measured on an STM32H7]. A chain `dev -> drv -> class_ops -> fn` has 3 such steps and
  cannot dual-issue with itself. On an M7 the loads in front of the pointer are the certain cost [A].

### 1.3 Flash or RAM

- The tables of all manuals assume zero wait states [V M0TRM 3.3, M3TRM 3.3]. In flash with wait states every refill also pays them unless a prefetch buffer or cache hits [A].
- M7 at 216 MHz, 7 wait states, an FFT (long loops, few calls): ITCM RAM 112,428 cycles, flash + I-cache 118,653 (+5.5 %), flash + accelerator 118,577; QSPI with I- and D-cache
  176,441 (+57 %) [V AN4667 T7]. H7 at 480 MHz: flash 1.06, QSPI 1.77 times the ITCM time [V AN4891 T9]. Straight loops hide wait states; call-heavy code hides fewer [A].
- M7TRM 5.7.7 assumes 64 bits per cycle of fetch bandwidth [V].
- kw-rtos runs from code RAM, so P is the whole cost if that RAM has no wait states. **Whether it has is a question for the hardware owner.** One wait state makes
  every form with fewer branches better than shown here.

### 1.4 Where a function pointer costs more, and where not

| Part | M0 | M3 / M4 | M7 |
|---|---|---|---|
| the branch itself | **-1**: `BLX` 3, `BL` 4 | 0: both 1 + P | 0 if predicted; UNKNOWN if not |
| loads to find the pointer | 2 each | 2 each: a chain does not pipeline | about 3 each |
| today's class call (3 loads) | **+5** | **+6** | 3 dependent loads, 1 indirect branch |
| register for the target | the 4th argument uses r3, so one of r4-r7 is needed and saved: +2 to +4 | r12 is free, but GCC 13 saves r4 all the same in a wrapper (4.4) | as M3 |
| no inlining | the callee's frame, argument moves, no constant folding: 14 of 31 cycles in the model | 10 to 14 of 22 to 28 | half the instructions |
| dead code | every operation in a table stays in the image; `--gc-sections` cannot remove it | same | same |

So "the pointer breaks the pipeline" is true for the M7 only, and there only for a wrong prediction. M0, M3 and M4 refill the pipeline for a direct call, too.

## 2. How existing systems do it (structure only)

| System | Technique | For kw-rtos |
|---|---|---|
| Linux `static_call` | Named call with a direct branch; "Updates to a name will modify the trampoline's branch destination"; with inline support the call sites are patched; without it, plain function pointers. A module gets the right to call but not to change (`EXPORT_STATIC_CALL_TRAMP`) [V LSC] | On M0 the trampoline (+5 for up to 3 argument words, +13 for 4) is no better than the pointer (+5). Patching needs a table of sites and cache maintenance. Choose at build time |
| Linux `INDIRECT_CALL_1` | Compare with the expected function, call it directly, else use the pointer; compiled only with retpolines [V LICW]. The DMA core calls the direct mapping without its table [V LDMA] | Pays only where an indirect branch costs tens of cycles. Measured as (h): no gain |
| Linux `file->f_op` | The open file takes its operations from the inode; for a device node they are replaced by the driver's before `open` [V LVFS] | Form (f): one load less, and `open()` may choose a table (closed, suspended, read-only) |
| Zephyr device API | `struct device` holds `api`; a class function loads it and calls. "They will always be included in the binary even if unused" [V ZDRV]. `DEVICE_DT_GET` is the address of a global object, no lookup [V ZDEV]. `DEVICE_DT_INST_ASSUME_ANY`: with one enabled node `config` and `data` become constants [V ZDRV] | Table in the device = (b). One device with constants = (c2) |
| Zephyr system calls | Without user mode the wrapper calls the implementation; with it, a test at run time; `__ZEPHYR_SUPERVISOR__` removes the test for kernel code [V ZSYS] | No common entry with a mode test: isolated programs get other addresses from the loader (decision M23 of `decisions/modules-symbols.md`; section 5.4) |
| Zephyr LTO | An option; excludes code relocation, needs local declaration of the interrupt tables [V ZKC] | LTO restricts other features; keep it an option |
| Zephyr RTIO | Submission and completion queues, chains, one context for many transfers [V ZRTIO] | The gain is fewer calls and locks per byte. `kw_i2c_msg[]` and `kw_spi_buf[]` arrays already do the useful part |
| FreeRTOS | API = C functions called directly; with an MPU a second set of wrappers [M] | the model for `kw_*` |
| ThreadX | `tx_mutex_get` is a macro: `_txe_...` (checks) or, with `TX_DISABLE_ERROR_CHECKING`, `_tx_...` [V TXAPI]. Modules go through one dispatcher with request numbers [V TXMOD] | Checks as a layer that can be left out: yes. A dispatcher for modules: no, one switch more per call |
| newlib | `_write_r(reent, fd, ..)` around `write`, copies `errno` into the structure [V NLIB] | Avoid. `write` in a program is an alias of `kw_posix_write` (posix-isolation D1): no layer |
| picolibc | No `struct _reent`, thread-local variables [V PICO1]; `FILE` holds `put` / `get` pointers per character, or POSIX read / write [V PICO2] | One pointer call per character is the wrong grain: format into a buffer, write once |
| vDSO | Calls that need no privilege run as ordinary functions on readable data [V VDSO] | With isolation: `clock_gettime`, `getpid`, `errno` need no gate if the data are readable |

Common pattern: bind at build time what the build knows, keep the indirect form for what is known at run time only, and move the cost to `open()`.

## 3. Class calls: variants (a) to (h)

Model: class with 4 operations, driver structure of 13 pointers, device of 4 words, as in `include/kw/device.h`. The driver function writes one register and counts: 15 cycles on
M0. Numbers are the whole `app()`: frame, call, driver, return. `-Os`, wrappers `always_inline`. M7: instructions, x = indirect branches, l = dependent loads in front of it.
Every M0 number was run on kwemu.

| Variant | M0 | M3 | M7 | Image M0: 1 dev / 3 dev / 3 dev, 2 drivers | per call site |
|---|---|---|---|---|---|
| (a) today, `drv->class_ops->put` | 36 | 28-34 | 15, 1x 3l | 328 / 416 / 584 | 14 |
| (a) with a wrapper the compiler did not inline | **49** | 30-38 | | 328 / 416 / 584 | 10 |
| (b) `dev->ops->put` | 34 | 26-32 | 14, 1x 2l | 324 / 420 / 588 (+4 per device) | 12 |
| **(c) direct, `#define kw_port_put xa_put`** | **31** | **22-28** | **12, 0x** | **264 / 352 / impossible** | 10 |
| (c+t) direct, tables kept for modules | 31 | 22-28 | 12, 0x | 316 / 404 / - | 10 |
| (c2) direct, one device, constant configuration | 31 | 21-27 | 13, 0x | 280 / - / - | 10 |
| (d) `switch (dev->num)` | 44, second driver 48 | 24-32, 28-36 | 13-16, 0x | 276 / 372 / 496 | 10 |
| (e) LTO of (a), device known at build time | 35 (today 39) | 25-31 | 14, 0x | 316 / 416 / 568 | 14 |
| (e) LTO of (a), device through a pointer | 36: no gain | 28-34 | 15, 1x 3l | same | 14 |
| **(g) driver function inlined** | **17** | **12-14** | **8, 0x** | 264 / 352 / impossible | 10 (24 on M7 at `-O2`) |
| (h) `if` + direct call, else table | 37, other driver 45 | 27-33, 34-44 | 16, 0x | 376 / 464 / 632 | 32 |

Findings [T]:
- (c) wins 5 cycles and 64 B: the 16 B table, the operations nobody calls, 4 B per call site. If modules may use the class, keep the table (c+t): 12 B less than (a), same speed as (c).
- (d) is slower than the pointer on M0, because the switch lives in a function, which is a layer there. It is the smallest form for two drivers (496 against 584 B) because
  unused operations disappear. It cannot take a loadable driver unless `default:` uses a table.
- (e) LTO does what we hoped only when the call names the device (`&kw_dev_uart0`). It does not find out that all devices have the same driver. It also costs 6 B per device in
  alignment. Direct binding gives more, without LTO.
- (c2) gains nothing on M0: the address of a constant is a literal load, as expensive as `dev->cfg`.
- (g) halves the call, for functions of a few instructions only (`poll_out`, timer read, watchdog feed). Its body then exists once per call site.

### 3.1 The open file, (f)

`app() -> kw_dev_write() -> driver write -> back`, code as in `drivers/core/kw_device.c`. "+" is the cost above calling the driver directly.

| Form | M0 `-Os` | M0 `-O2` | M3 `-Os` | M3 `-O2` | Code M0 `-Os` | RAM per file |
|---|---|---|---|---|---|---|
| today: `file_ok()`, then `f->dev->drv->write` | **+52** | +28 | +34-40 | +16-18 | 32 + 30 shared | 0 |
| checks, `f->ops->write` | +50 | +28 | +32-38 | +20-22 | 30 + 30 | 4 |
| checks, `f->write` | +48 | +26 | +30-36 | +18-20 | 28 + 30 | 4 per function |
| checks, direct call | +47 | +25 | +28-34 | +12-14 | 28 + 30 | 0 |
| `f->ops->write`, a table of refusing functions for closed files | +16 | +16 | +6-8 | +6-8 | 10 | 4 |
| **the same, `always_inline`** | **+3** | **+3** | **+4** | **+4** | 0 | 4 |

The checks cost ten times the pointer. `file_ok()` at `-Os` is a real call with three saved registers. Moving the test into the table pointer removes it: a closed file points to a constant table
whose functions return `KW_EINVAL`. The "device is ready" test is done twice today: driver rule and `kw/device.h` say that a driver asks `kw_dev_is_ready()` again under its lock, and only that answer holds.
The first test can go for drivers that take a lock; it must be written into the driver rules [A]. Price: one constant table of refusals (52 B as a `struct kw_driver`) and 4 B per open file.

### 3.2 Meaning for the rest

| | loadable drivers | derived boards and chips | debugging |
|---|---|---|---|
| (a), (b) | yes | nothing to do | a breakpoint on the driver function; a watchpoint on one table |
| (c), (g) | the class falls back to (a) where the devicetree has a device that waits for a module; the tables stay when the image takes modules | the generator decides for each board from its own devicetree; no source names a chip | the best back trace; (g): a breakpoint hits every inlined copy, no single symbol |
| (d) | needs a default branch with a table | the generated switch changes with the board | good |
| (e) | exported functions stay, because the export table holds their address [A] | nothing | names get suffixes, frames disappear |
| (f) | yes: a module's table lives as long as a file is open, the reference already guarantees that | nothing | a file shows its driver directly |

**Derived case, tested** (`derive.py`; same sources, only the generated header differs, run on kwemu):

| Board | Generated line | Result |
|---|---|---|
| base, one port of IP `xa` | `#define kw_port_put xa_put` | 31 cycles |
| derived, two more ports of the same IP | same | 31, every device right |
| derived, third port is IP `xb` | none, table | 36, each device reaches its own driver |
| derived chip, IP replaced by `xb` | `#define kw_port_put xb_put` | 31 |
| derived, a second port waits for a module | none, table | 36 |

Rule for the generator: bind a class directly when all its enabled devices have one built-in driver and none waits for a module. An IP variant or quirk of the same driver changes nothing: it is
data in `cfg`. The header needs one line per operation and class. `KW_CFG_DIRECT_BIND` = 0 should switch it off for a comparison or a debug build [A].

## 4. Locks and the compiler

### 4.1 Round trips, nobody else active [T]

| Cycles | M0, 1 core | M0, 2 cores, software | M0, 4 cores, software | M0, 4, ASYM + word | M0, 4, hardware cell | M3, 1 core | M3, LDREX/STREX |
|---|---|---|---|---|---|---|---|
| spinlock pair | 19 | 211 | 247 | 197 | 132 | 11-17 | 34-44 |
| kernel lock pair | 19 | 226 | 262 | 201 | 147 | 11-17 | 38-48 |
| semaphore give + take | 133 | 523 | 599 | 489 | 359 | 95-119 | 141-173 |
| **mutex lock + unlock** | **194** | **614** | **686** | 580 | 450 | 133-169 | 200-248 |
| the same, already owned | 157 | 577 | 654 | 543 | 413 | - | - |

Bodies with their return, without the caller's `BL`. The reviewed arch-locks images; the spinlock and semaphore values agree with `arch-locks.md` 4.3. The hardware cell is a model: the synclock IP is unknown.
The kernel in `work/impl` (M3 board with 4 cores, today's code) needs 223-283 for the mutex pair, because the core number comes from a board function and `kw_current()` and `kw_nwait()` are not inlined.

### 4.2 Shorter

| | M0, 1 core | M3, 1 core | M3, LDREX/STREX | Code |
|---|---|---|---|---|
| mutex: one masked section in one function; several cores: one compare-and-swap on the owner word | **82** (now 194) | 54-66 | 44-52 | 120 / 100 B + the slow path |
| descriptor: `get` + `put` with a lock each, as designed | 148 | 104-128 | same on one core | 144 B |
| descriptor: look up and check, no count | **43** | 28-30 | 28-30 | 68 B |
| ring, one byte in and out, spinlock | 133 | 91-115 | - | 124 B |
| ring, one producer and one consumer, no lock | **37** (49 with DMB) | 28-32 | 31-35 | 62 B |

The mutex row is a model without the "called from an interrupt handler" test (about 6 cycles per call on M0) and without a proof. It needs: a mutex with waiters always has an owner
(today's hand-over does that), and on several cores a "somebody waits" bit in the owner word. The arch-locks owner must check it [A].

### 4.3 Fewer

A `write()` on a device today, M0, before the first byte moves [E]: descriptor 148 + `kw_dev_write()` 52 + mutex of the driver 194 = **about 390 cycles**; on two cores with the software lock 532 + 52 + 614 =
**about 1,200**, because that is four spinlock pairs. With the forms above: 43 + 3 + about 94 = 140 on one core.

1. **Descriptor count only when a program has more than one thread.** With one thread nobody can close the file during the call. The process table knows the number of threads. The firmware's own threads
   share one table, so they keep the count, or a rule "do not close a file that another thread uses" [A, decision needed].
2. **References touched only by `open` and `close`.** `kw_dev_open()` already does it for the device; the descriptor count is the only per-call reference.
3. **One lock per call.** The driver's lock protects the hardware. Nothing above it needs one: `pos` belongs to the caller, and POSIX leaves concurrent use of one descriptor on a device to the driver [M].
4. **No recursion on hot paths.** Taking a mutex one already owns costs 80 % of a free one. Offer `_locked` variants to holders of `kw_<class>_bus_lock()`.
5. **Owner check instead of a lock** where data belong to one thread: a compare, about 5 cycles.
6. **Lock-free ring** for interrupt -> thread and thread -> interrupt, which is the UART case. On several M0 cores with the software lock it saves about 190 cycles at each end [E]. Each index has one writer; DMB between data and index.
7. **Move more per call:** message arrays, `write(fd, buf, 64)` instead of 64 `putchar()`. At 390 cycles per call this divides everything above by the length.
8. One core: `kw_spin_lock()` inline (lock: 2 instructions, 5 cycles, against 12 with the call). Modules keep the exported functions, because their file must fit any number of cores.

### 4.4 The compiler

**Tail calls** (`src/tail.c`, GCC 13.3) [T]:

| Wrapper | M0, `-Os` and `-O2` | M3 / M7 |
|---|---|---|
| passes its arguments on | `push; bl; pop` = 13 cycles, 8 B | `b.w`, 4 B |
| reorders or adds a register argument | same + moves | moves + `b.w` |
| test, then call | same | `cbz`; `b.w` |
| through a table, 4 arguments | `push {r4}`, `blx r4`, `pop` | `bx ip`, with a useless save of r4 |
| adds a 5th argument; changes the result | frame | frame |
| **calls a weak function** | frame | **frame**: GCC does not tail-call weak symbols on bare metal [V GCC51643] |

GCC has no sibling-call pattern for Thumb-1 [V GCCSIB]. What works on M0: `always_inline` in the header; `__attribute__((alias))` or an alias line in the export manifest when the prototypes match (0 cycles, 0 B); a `#define`.

**Options on two pairs of real kernel functions** (`kw_sem_give` / `take`, `kw_mutex_lock` / `unlock`) [T]:

| | M3, 4 cores (`work/impl`): sem, mutex cycles | bytes | both files | M0, 1 core (arch-locks): sem, mutex | bytes | both files |
|---|---|---|---|---|---|---|
| `-Os` today | 147-179, 223-283 | 308, 422 | 9,900 | 133, 190 | 314, 428 | 9,144 |
| `-O2` | 134-164, 195-241 | 588, 852 | 16,352 | **140, 196** | 364, 508 | 11,428 |
| `-Os`, one unit (what LTO sees) | 147-179, 223-283 | 308, 422 | 9,820 | **78, 142** | **278, 396** | **8,848** |
| `-O2`, one unit | 102-116, 166-196 | 708, 992 | 17,360 | 96, 147 | 320, 504 | 11,564 |
| `-Os`, one unit, `flatten` on the four | 116-124, 175-205 | 2,028, **8,592** | 19,712 | 91, 170 | 700, 2,536 | 11,408 |

- `-O2` buys 9 to 13 % on M3 for 65 % more code, and is slower on M0. Use it per file only after a measurement; `kw_device.c` at `-O2` (tree-build) halves the checks of 3.1, but removing them is better and smaller.
- `flatten` pulls the slow paths in as well, and on M0 the register pressure eats the gain. Instead: a short function with the fast path and a `noinline` slow path. `always_inline` on leaf helpers is safe.
- **Alignment:** at `-Os` GCC ignores `-falign-functions` (same bytes, same cycles); at `-O2` the default is 4, and 8 costs +236 B in 16 KB. `__attribute__((aligned(8)))` works at `-Os`. No effect on M0 without wait states [V M0TRM T3-1:
  fixed costs]; on M3 it can save up to 2 cycles of P when the target is a 32-bit instruction on a halfword address; on M7 it fits the 64-bit fetch [A].
- **Placement:** hot code belongs into code RAM, on M3 / M4 below 0x20000000 (1.1). Between functions in the same RAM the order does not matter without a cache [A].

## 5. Loadable modules

### 5.1 One call from a module into the firmware [T]

Caller, call, a function of three additions, return; "+" against a `BL` inside the firmware (M0 19, M3 14-20).

| Import | M0 | M3 / M4 | Bytes of RAM | Reaches |
|---|---|---|---|---|
| designed, M0: `mov ip, pc; b tail` + slot + shared tail | **+18** | - | 8 per import + 12 | anything |
| self-contained M0 veneer | +13 | - | 12 per import | anything |
| short M0 veneer through r3, at most 3 argument words | +5 | - | 8 per import | anything; the packer does not know the number of arguments |
| designed, M3: `ldr.w pc, [pc]` + slot | - | +5 | 8 per import | anything |
| **literal and `BLX` in the caller (`-mlong-calls`)** | **+1** | **+2** | 4 per literal + 0 to 4 per site | anything |
| `movw / movt / blx` | - | +2 | 6 per site more | anything; needs two patched halves |
| pointer to a table of functions | +3 | +4 | 2 to 4 per site more | anything; fixed order of the functions |
| `BL` patched by the loader | **0** | **0** | **0** | +-16 MB [V V6M]: code RAM to code RAM, **not** from data RAM |

The place of the module (0x10000 or 0x20008000) changes none of the M0 numbers. On M3 / M4 add the slow fetches of 1.1. RISC-V: `JAL` reaches +-1 MiB, `AUIPC` + `JALR` everything, 8 B [V riscv-port.md]; GCC with `medany` emits the pair, so
"patch in place" is the natural form there and the 16 B veneer of D2 is the slow one (not compiled: no RISC-V compiler) [A].

### 5.2 Bytes in real modules [T]

Drivers of the DMA and bus designs and two samples, `-Os`. "Import RAM" = veneers with slots and tail, or growth of the code by literals. "File" = import RAM + fix-up units.

| Module | Code M0 | Imports / sites | M0: veneers | M0: literals | M0: `BL` | M3: veneers | M3: literals | File M0: veneers / literals / `BL` |
|---|---|---|---|---|---|---|---|---|
| pl080 | 972 | 8 / 14 | 76 | 56 | 0 | 64 | 64 | 92 / 84 / 76 |
| pl330 | 2,264 | 9 / 23 | 84 | 80 | 0 | 72 | 88 | 102 / 118 / 100 |
| dma250 | 1,260 | 7 / 14 | 68 | 64 | 0 | 56 | 60 | 82 / 92 / 70 |
| xi2c | 732 | 8 / 13 | 76 | 48 | 0 | 56 | 44 | 92 / 68 / 74 |
| xuart | 432 | 2 / 4 | 28 | 8 | 0 | 8 | 4 | 32 / 12 / 20 |
| hello_drv | 331 | 8 / 8 | 76 | 32 | 0 | 56 | 28 | 92 / 48 / 64 |
| 9 modules together | | | **516** | **324** | 0 | 376 | 320 | 618 / 476 / 476 |

Drivers call an import 1 to 3 times; the compiler keeps one literal per function and reuses the register. That is why literals win. They lose a few bytes in a module with many functions that share imports (pl330).

### 5.3 What the loader needs

| | Literals | `BL` in place |
|---|---|---|
| engine | **unchanged** (92 / 82 B here): the first literal of an import holds the key (flag 1), the others are "add the current addend" (flag 0). This is the stream of `modules-symbols.md` 3.4 as it is | + 226 B M0, 216 B M3: encoder and a second list (key, count, sites), since a site is a halfword and the 15-bit index counts words |
| packer | `stubs` defines a function import without a veneer as 0; `pack` takes the first literal as the slot if its addend is 0. Without that change each import costs 4 B more | new list, reach check |
| calls that stay `BL` | GCC's switch helper on M0 (`__gnu_thumb1_case_*`): it finds its table through LR, so it keeps a veneer, or libgcc's copy is linked into the module. The packer must keep both forms | same veneer |
| cache | one `kw_arch_code_sync()` after the last fix-up, as designed. Literals are data in the code area: written by data access, so the D-cache is cleaned over the same range | same |
| hostile or damaged file | index < N, as today; a literal can only become the address of an export | also: both halves must be a `BL`, target in reach, no overlap with other units. Refused in the test |
| time | same as today | 73 cycles per site |

**End to end** (`e2e.py`): a module of two files with imports of 1, 3, 4 and 5 arguments, imported data, a division helper and a switch was built both ways, packed into the designed units, fixed by the *same* M0 loader code, and run at
0x10000 and at 0x20004000. All results right. One call `f1(a) + 1`: **36 -> 19 cycles**; three calls: 97 -> 42; image 292 -> 264 B; units 14 -> 18 B.

The three reasons of D1 against fix-ups per site: (1) "needs instruction patching": not with literals, they are data; (2) "compiler helpers reached with `BL`": true for the M0 switch helper only; division follows `-mlong-calls`;
(3) "calls between the files of one module stay branches": with the option they become literal calls (+1 cycle, one unit). Where that matters: mark the module's own functions `short_call`, or put `#pragma long_calls` around the
SDK's declarations instead of using the option [M; the pragma is not tested]. D2 rejected the self-contained veneer for size; literals are smaller than the smallest veneer.

### 5.4 Calls into a module, class calls from a module, isolation

- **Firmware -> loadable driver:** `struct kw_device` in RAM, same table path: 36 cycles on M0, the same as for a built-in driver through the table. No veneer. A trampoline that the loader patches would not be faster (section 2).
- **Module -> class function:** the header's inline wrapper reads `dev->drv->class_ops` in the module: +5, no import, no export, no veneer. An exported `kw_i2c_transfer()` would cost +1 for the literal, 13 for the layer on M0, and +5 for the
  pointer inside = +19 [E]. So the operations table is the *fast* interface for modules. The class token (decision M6, point 9) already protects its layout.
- **Module -> kernel (`kw_mutex_lock`), program -> POSIX (`write`):** +1 on M0. The rest is the cost of the function.
- **Isolation:** the loader fills the same literals from the gate table (decision M23). One fix-up engine, one packer, nothing in the module file differs. `BL` in place would need the gates within reach.

## 6. Exported symbols under direct binding

What the table costs does not change: 8 B per export + 4, a binary search while loading, nothing per call. What changes [A unless tagged]:

1. **Export generic functions only.** A manifest never lists a driver function; `kwmod.py exports` should refuse a name that comes from a component of kind driver. A module that imported `xa_put` would run on one board and fail on its derivative.
2. **Module builds never see the binding header.** Under `KW_MODULE_BUILD` the class headers use the table form. One module file then runs on the base board (direct) and on the derived one (table).
3. **Take the ABI digest from the module's view.** The export step reads the declarations of the firmware build (`shared.md` 12). With `#define kw_port_put xa_put`, or with an inline form of `kw_spin_lock()` on one core, that view differs between
   derived boards although the binary interface is the same. Compile the probe with `-DKW_MODULE_BUILD=1` and without the binding header. **Test to add:** the key files of a base board and of its derivative with another number of drivers are equal in
   all common names.
4. **Inline in the firmware, exported out of line.** `kw_spin_lock()`, `kw_dev_write()`, `kw_atomic_*`: a second body for modules, present only in images with an export table. `kw_atomic_*` already works this way. Mark it in the manifest, so that
   the size report can show "exports only" bytes.
5. **An export keeps code alive.** In the model, tables for modules cost 52 B per class (316 against 264 B): 16 B table and three operations nobody calls. So one manifest per component, chosen per image, stays right, and a class without a `<class>.exp`
   in the image is bound directly and loses its table.
6. **Aliases are free layers:** `write = kw_posix_write` costs 0 cycles, a wrapper function 13 on M0. Prefer alias lines with the existing prototype check.
7. **LTO:** an exported function stays because its address is in `kw_exports.c`; the compiler may make a specialised copy for internal callers. Weak functions must not be exported names of hot paths (4.4).
8. A function removed or changed by thinning gets `v=N`, or the key-file gate stops the build. The gate already does what is needed.

Derived boards: more or fewer exports only through the board's own `EXPORTS` list; the class rule of 3.2 decides the binding; a module built for the base loads on the derivative if the CPU kind is the same and all keys exist (`kwmod.py check` proves it at build time).

## 7. Proposed order of work

| | Change | Gain on M0, one core | Size | Risk |
|---|---|---|---|---|
| 1 | `always_inline` on class wrappers and accessors; `kw_spin_lock` inline on one core | 13 per class call; sem pair 133 -> 78 | smaller on M0 | none |
| 2 | modules with `-mlong-calls`; veneers for helpers that need `BL` only | 17 per import call | -37 % import RAM | packer change; run on M3 still open |
| 3 | `f->ops`, table for closed files, checks once | about 50 per file call | 4 B per file, less code | driver rule on `kw_dev_is_ready()` |
| 4 | descriptor count only with several threads | about 105 per call | smaller | rule for firmware threads |
| 5 | mutex with a short fast path | about 100 per pair | 0 to +100 B [E] | needs the checks of arch-locks |
| 6 | generated direct binding per class | 5 per call | -64 B per class | digest rule, section 6 |
| 7 | driver function in a header, for named tiny operations | 14 more | 0 to +14 B per site | only where a profile asks for it |

Not proposed: switch over driver numbers, `if` + direct call, LTO as a requirement, `flatten`, `-O2` on M0, `BL` in place, a dispatcher for modules.

## 8. How it was measured

- `tech/kwemu`: copy of `scripts/kwemu`, schedule `cycles`: Cortex-M0, zero wait states, 1-cycle multiplier. It has never been compared with a chip.
- `tech/t2.py`: interprets the text of `objdump -d`, counts by the tables of 1.1. In `dispatch.py`, `filepath.py`, `veneer.py` and `fast.py` its M0 results are asserted equal to kwemu; the M0 columns of `opt.py` and all M3 values come from it alone. M3 ranges use the load pairing rule of M3TRM 3.3.2,
  DMB = 1, `STREX` that succeeds. **No M3, M4 or M7 code has run on hardware or on a full simulator.**
- M0 lock rows: linked firmware images of the arch-locks design review on kwemu, other cores halted (so no contention; waiting is extra).
- The sources in `work/impl` and in the other design directories were read only. The class and file models are models: they have the structure layouts of `kw/device.h`, not its code; `file_ok()` and `kw_dev_write()` are transcribed.
- GCC 13.3.Rel1. Other compilers may inline and tail-call differently: a test should count the instructions of the hot paths (`kwlint.py` or `kwsize.py` could hold a budget per path).

| Program | Section | | Program | Section |
|---|---|---|---|---|
| `dispatch.py`, `derive.py` | 3 | | `modstat.py`, `patch.py`, `e2e.py` | 5.2, 5.3 |
| `filepath.py` | 3.1 | | `locks.py`, `fast.py` | 4.1, 4.2 |
| `veneer.py` | 5.1 | | `opt.py`, `tail.sh` | 4.4 |

## 9. Sources

| Key | Document |
|---|---|
| M0TRM | Cortex-M0 TRM r0p0, DDI 0432C, table 3-1, 3.4: documentation-service.arm.com/static/5e8e294afd977155116a6a5b |
| M0PTRM | Cortex-M0+ TRM r0p1, DDI 0484C, table 3-1: .../60411750ee937942ba301773 |
| M3TRM | Cortex-M3 TRM r2p0, DDI 0337H, 3.3.1, 3.3.2: .../5e8e107f88295d1e18d34714 |
| M4TRM | Cortex-M4 TRM r0p1, 100166_0001_04, 2.3.1, 3.3: .../5fce431be167456a35b36ade |
| M7TRM | Cortex-M7 TRM r1p1, DDI 0489D, 1.2, table 3-3, 4.1, 5.7.7: .../5e906da3c8052b1608760e3d |
| M7DS | Arm Cortex-M7 processor datasheet, arm.com |
| V6M | ARMv6-M ARM, DDI 0419E, A4.1.2, table A4-1 (read in `cortex-m-arch.md`) |
| AN4667, AN4891 | ST application notes, rev 4 table 7; rev 7 table 9 |
| SEMI [S] | semiaccurate.com 2015-04-30, report on Arm's presentation of the M7 |
| QUIN [S] | quinapalus.com/cm7cycles.html, measured on an STM32H730; its author warns that the rules are inferred |
| LSC, LICW | Linux `include/linux/static_call.h` (header comment), `indirect_call_wrapper.h` |
| LDMA | Hellwig, "avoid indirect calls for DMA direct mappings", lore.kernel.org 2018-12 (search extract) |
| LVFS | docs.kernel.org/filesystems/vfs.html, opening a file |
| ZDRV, ZSYS, ZRTIO, ZKC, ZDEV | docs.zephyrproject.org: drivers, syscalls, rtio; `Kconfig.zephyr` (LTO); doxygen of `device.h` (search extract) |
| TXAPI, TXMOD | ThreadX `common/inc/tx_api.h`; ThreadX Modules chapter 1 |
| NLIB | sourceware.org/newlib/libc.html, syscalls (first part of the page only) |
| PICO1, PICO2 | keithp.com picolibc 2021 notes (search extract); picolibc `doc/os.md` |
| VDSO | man7.org vdso(7) |
| GCCSIB, GCC51643 | gcc-patches 2016-05, "Skip tail call tests on Thumb-1 targets"; PR 51643 (search extracts); both confirmed by 4.4 [T] |

## 10. Open

1. Wait states of the code RAM and data RAM; whether the M7 has the BTAC, caches or TCM: hardware owner.
2. Cost of an indirect branch on the M7, predicted and not: `DWT_CYCCNT` on a board, with `ACTLR.DISBTACREAD` for comparison.
3. A module with literals on a real ARMv7-M; the fix-up engine is the same C code, the result has not been executed there.
4. May two firmware threads use one descriptor while a third closes it? Decides 4.3 item 1.
5. The short mutex on several cores: model check by the arch-locks owner; on M0 with the software lock it still needs one guarded operation per lock and one per unlock.
6. RISC-V: nothing compiled. Literals work with `medany` only if GCC is told to load addresses from memory; the pair `auipc` / `jalr` patched in place is the likely choice.
