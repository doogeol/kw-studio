# kw-rtos design, wave 2: POSIX-like layer for user programs, and optional isolation (area `posix-isolation`)

Firmware only (`SEPARATION.md`): nothing here exists in, or is shared with, `kw-rom/` or `kw-bl1/`.
Paths are relative to `kw-rtos/`. "Program" = user executable module (`KW_MOD_APP`); "driver module" = `KW_MOD_DRIVER`.
Sources: **FD** `briefs/foundation.md`, **BR** `briefs/posix-isolation.md`, **BC** `bus-class.md`, **MS** `modules-symbols.md`, **AL** `arch-locks.md`,
**SH** `decisions/shared.md`. Tags: [V] verified in a source document, [M] memory, [A] assumed, [P] measured by compiling probe code (BR 5),
[T] compiled or run for this design in `tmp-posix-isolation-w2/` (arm-none-eabi-gcc 13.3 `-Os`, Cortex-M0+ / Cortex-M3; host run), [E] estimate, [R] measured or run by the adversarial review of this design (its scratch files are not part of the tree).
Sizes are bytes, "x / y" = Cortex-M0(+) / Cortex-M3.

Two options, both 0 by default: `KW_CFG_POSIX` (component `posix`, `lib/posix`) and `KW_CFG_USERSPACE` (component `user`, `subsys/user`, plus
files in `arch/`). `KW_CFG_USERSPACE=1` needs `KW_CFG_POSIX=1` and `KW_CFG_MODULES=1`.

Order of the owner of 2026-12-24, 11:20 and 11:24 (thin-layers): the native functions are the normal interface and nothing below this layer knows it; POSIX descriptors exist
for files of the file system and for the console only; a device cannot be opened by a path, and there is no `ioctl()`. `thin-layers.md` (5, 9) wins over this document; its section 12
is carried in here and every changed place is marked "(thin-layers)"; places marked "(13:25)" carry the decisions of `decisions/shared.md` 21, entry 13:25, which win over
`thin-layers.md`; "(INT-n)" marks the corrections of the integration review of 2026-12-24 (drivers and storage), "(IP-n)" those of its part about modules, programs, POSIX and isolation (C printed at an (IP-n)
place was compiled for the host, Cortex-M0 and Cortex-M3). The new forms of 4.1 and 4.2 are models and sums [E], not compiled code.

## 1. Decisions

### 1.1 The POSIX layer

**D1. One API, the standard semantics.** The firmware implements each call once, as `kw_posix_<name>()`, with the POSIX contract (result, or -1 and
`errno`); a program imports it under the standard name through an export line beside the function (`KW_EXPORT_AS(posix, open, kw_posix_open);`, MS D9; thin-layers); firmware code may
call the same functions. *Reason:* one body per call, the generated assertion of MS compares the two prototypes, no wrapper in the module.
*Rejected:* a kernel-style core (`kw_fd_*`, negative codes) with errno wrappers on top (+10 B per call, two APIs to document); wrappers inside every
module (6-12 B per call and module, BR 8.8 D). *Cost:* a firmware caller pays the errno store on a failure path (8 B of TCB, D8).

**D2. Three tiers, cut by size** (BR 5; the whole layer was budgeted at 4,000 B):

| Tier | Option | Calls | Code + exports M0 / M3 |
|---|---|---|---|
| must | `KW_CFG_POSIX` | `open close read write lseek` (thin-layers: no `ioctl`); `__errno`; `printf vprintf dprintf vdprintf snprintf vsnprintf puts putchar getchar`; `clock_gettime nanosleep usleep sleep`; `exit _exit abort getpid`; from the C library `memcpy memmove memset memcmp memchr strlen strcmp strncmp strcpy strncpy strchr`; with `KW_CFG_POSIX_FILES > 0` paths on littlefs, `unlink stat` | about 2,400 without files (thin-layers [E]; was 3,190 / 3,240), section 7 |
| should | `KW_CFG_POSIX_TIER2` | `perror fsync fstat isatty` (thin-layers: no `fcntl`); `strtol strtoul atoi strrchr strnlen`; with files `mkdir rmdir rename` | about 800 [E] |
| optional | `KW_CFG_POSIX_THREADS` | `pthread_create join exit self detach`, `sched_yield`, 5 mutex, 6 condition, 7 semaphore calls | about 1,100 [P + E] |
| optional | `KW_CFG_POSIX_DIR` | `opendir readdir closedir` | about 240 [P + E] |
| optional | `KW_CFG_FMT_LL` | `%lld %llu %llx` | +112 / +96 [P] and the 64-bit division helper |
| in the module | SDK headers only | `malloc free calloc realloc` (D17); `fprintf fputs fputc fflush fileno`, `fopen fclose fread fwrite fgets fgetc fseek ftell` as inline code over the descriptor calls (D14); `ctype.h`, `assert.h`, the `pthread_attr_*` setters | 0 in the firmware |

`unlink` and `stat` are in the first tier because they cost 24 and 72 B [P]. `fstat`, `fsync` and `isatty` were there too and moved to
tier 2 in the revision: the review measured 88, 60 and 40 B for them, and with them tier 1 with files used the whole 4,000 B (section 7).
*Rejected:* one switch for
everything (4.9 KB for programs that print and sleep); `poll`, `dup`, `mq_*`, `atexit`, signals, `time()` (no wall clock exists), and since thin-layers `ioctl` and `fcntl`: not offered.

**D3. Headers: the SDK owns every standard header a program includes; the toolchain supplies only the compiler's own** (`stddef.h stdint.h stdarg.h
stdbool.h limits.h stdalign.h stdnoreturn.h float.h iso646.h`). The headers live in `lib/posix/include/` (and `string.h`, `stdlib.h`, `inttypes.h`
in `lib/libc/include/`), are include directories of target sets only, and reach `<sdk>/include/` through the export step (MS 3.9: headers that the
headers of the `KW_EXPORT_HEADER` lines include; `-I<sdk>/include` precedes the toolchain's directories [P BR 2.3]). `kw/heap_impl.h` (D17) is the exception: it lies in `include/kw/`, which the export step copies as a whole, because no header of an export line can include it (it defines functions and needs `KW_HEAP_BYTES`). *Reason:* declared = exported (a call the
firmware lacks is a compile or pack error, not `KW_ENOSYM` on the chip); no hidden data imports (`_impure_ptr`, `_ctype_`); works with the
project's `-std=c11 -ffreestanding` without feature macros; independent of the C library of an unknown RISC-V toolchain;
`semaphore.h` does not exist in newlib anyway [P]. *Rejected:* newlib's headers plus three of ours and four `-D` options (BR 8.2 a).
*Cost:* 17 small headers to maintain (thin-layers: no `sys/ioctl.h`); 0 B on the target.

**D4. Numbers and layouts are those of newlib 4.4 for 32-bit Arm** (errno values, `O_*`, `SEEK_*`, `CLOCK_*`, `S_IF*`, `time_t` 64 bit,
`struct timespec` 16 B, `struct stat` 88 B, `off_t` = `long`, handles of 4 B, `pthread_attr_t` 32 B) [V BR 2.1], defined ONCE in
`include/kw/posix_abi.h` under `KW_` names; the standard headers define the standard names from them. On a target the structure tags ARE the standard
ones (`struct kw_timespec` is the macro spelling of `struct timespec`), on the host they stay `kw_` so that tests can include the host's C library.
*Reason:* Zephyr and picolibc use the same errno numbers; one place
to change. *Rejected:* own numbering (nothing gained); littlefs numbers (three differ from every C library). *Cost:* `O_CLOEXEC`,
`O_DIRECTORY` and, since thin-layers, `O_NONBLOCK` are not defined. A tool test compares all values with the installed newlib. `include/kw/kw_fs.h` had the names `KW_O_*`, `KW_SEEK_*` and `struct kw_dirent` with littlefs' values and members; they are renamed there (CR-FS-1), so that this header is their only place and both headers can be included together.

**D5. A program is compiled with the image's flags** (`-std=c11 -ffreestanding`): the compiler then does not turn `printf` into `puts`
or `putchar` [P BR 2.3]; the only calls it invents are `memcpy memset memmove memcmp`, which the group `libc` has. `kw_add_module()` is unchanged.

**D6. No start-up object in the module.** The loader's `app_entry()` is the start-up code: data is in the image, the loader clears `.bss`,
constructors are refused by `kwmod.ld`, `argv` lies at the top of the stack, `main()` is the entry of the file, its return value goes to
`exit()`. The POSIX layer adds two calls to the loader (D7). *Rejected:* `crt0.o` in the SDK (20-40 B per program, a packer rule for the entry
symbol, and nothing for it to do). *Cost:* 0 B per program.

**D7. A running program is a "process" record; a thread knows its process by one byte.** `kw_thread_t` gets, with `KW_CFG_POSIX`, `uint8_t px_proc`
(0 = none, else slot 1..`KW_CFG_POSIX_PROCS`), `uint8_t px_flags` and the errno word of D8: 8 B per thread, 12 with isolation (the padding behind `sched_lock` is
used up by AL 3.10). `kw_thread_create()` sets `px_proc` to 0. The main
thread sets its own byte in `app_entry()` (`kw_posix_proc_enter()`), and a thread made by `pthread_create()` gets its creator's slot in
its entry function. Nothing is inherited: a thread that a driver or the firmware creates while it serves a program's call would
otherwise count as a thread of that program, outlive it and later see the descriptors of the next program in the slot. For the same
reason a thread that a program makes with the native `kw_thread_create()` is a firmware thread (slot 0) and cannot use the program's
descriptors. A driver module is trusted firmware code: what its threads or its `init()` open belongs to slot 0, and the driver closes
it in `exit()`. The purge cannot do that for it, because a driver's `init()` runs in the loading thread, for which `kw_mod_base()` is
NULL (SH 16, CR-SH16-1). File slots of process 0 stay with process 0 for good (D9; thin-layers).
The slot is reserved before the
thread exists (`kw_posix_proc_start()`), so a full table fails the load with `KW_ENOMEM` instead of a call inside the program. `getpid()`
returns the slot number. *Rejected:* `kw_mod_base(kw_thread_self())` on every call (a walk of the module list under a spinlock for each `read()`);
the public `user_data` pointer (firmware threads use it for their own data). *Cost:* 8 B per thread (12 with isolation), 8 B per slot (13:25: with `threads_made`, 4.1), 3 lines in the kernel (4 with isolation).

**D8. `errno` is an `int` in the thread object.** `__errno()` returns its address (12 B [E]); every thread has one, also firmware threads and
threads a program made with `kw_thread_create()`. A thread of an ISOLATED program keeps its `errno` in an `int` at the top of its user stack, because the
program must be able to read and write it; the address of that `int` is a second word, `uintptr_t px_uerr`, which exists only with `KW_CFG_USERSPACE=1`
(13:25: no union and no cast, neither of which the ABI tag could see through). *Rejected:* top of every stack (idle threads have no
stack object, creation must reserve it, BR trap 15); per module (wrong with two threads); newlib's `_impure_ptr` (76-320 B per module).
*Cost:* in D7's 8 B.

**D9. Descriptors have no table of their own: descriptor `3 + i` is file object `i`** (thin-layers; it replaces the table of `struct kw_ofile` with its reference counts). `struct kw_px_file { kw_file_t f; uint8_t owner; uint8_t busy; }`,
`KW_CFG_POSIX_FILES` of them; numbers are global. A caller sees its own files (`owner` = its process slot, 0 = firmware) and descriptors 0, 1, 2; any other number is `EBADF`. Every call on a file is two compares and the `kw_fs_*` function: no lock, no reference count and no
mutex in this layer; the mutex of the file system is the one lock (4.1). *Reason:* the reference count existed for a `read()` that blocks in a device for ever; a littlefs call waits for the medium only. A slot goes back to the common pool at `close()` only if its process is a
program that never called `pthread_create()`; a slot of a program with threads stays with it until it ends, a slot of process 0 stays with process 0 for good: so no thread can reach a file that ANOTHER process opened under the same number. *Cost:* 2 B of RAM per file object of the layer;
`KW_CFG_POSIX_FILES` must be the largest number of files that process 0 ever has open at one time plus those of the programs. `KW_CFG_POSIX_OPEN_MAX` is gone.

**D10. Descriptors 0, 1, 2 are the console** (thin-layers): `static const struct kw_device *px_con`, the serial device of `/chosen/stdout-path`; NULL is the null device (`write` returns `len`, `read` returns 0). `kw_posix_init()` sets it. Nothing of the port is
started or stopped: a port with a receive ring receives from its probe on (BC 4.3; INT-07), so a program that is killed leaves nothing behind. The driver of the port may also be a loadable one that comes later, or goes and comes again (IP-4): meanwhile `write` returns `len` and `read` is `ENODEV`. `kw_posix_console(dev)` changes the pointer to a port that is ready. `close(0..2)` succeeds and does nothing. The layer translates the line feed itself: the buffer is cut at every `"\n"` and CR LF is written (a
terminal's behaviour; BC D12 has no translation below). Input gets the matching rule: a CR read from 0 arrives as LF, because a terminal sends CR for the Enter key and `fgets()` waits for LF (about 24 B [E]); there is no echo and no line editing, and a program that needs the bytes unchanged calls `kw_serial_read()`. No console on the board or no driver
model: the null device. *Input policy (answer to BC R-PX-2):* a byte goes to exactly one reader (BC 3.3); the shell does not read while its
`run` command waits for a program, so a foreground program owns the input; a program started in the background (`load`) must not read descriptor
0, and if it does, it and the shell take bytes from each other, nothing else breaks. *Rejected:* a foreground token set by the shell (the
program can run before the shell has set it; 40 B and a race for a rule the shell already follows). *Cost:* 4 B of RAM.

**D11. A descriptor is a littlefs file or the console; the number tells** (thin-layers). There is no device behind a descriptor and no dispatch by a flag bit. A device is used with the functions of its class (`kw_dev_find()`, then for example `kw_serial_write()`).

**D12. Paths** go, unchanged, to the ONE file system that the firmware named with `kw_fs_set_root()` (`kw/kw_fs.h`; R-FS-3), the only call that names it (13:25: `kw_posix_mount()` is gone); there is no current directory, so a
relative path means the same as an absolute one. No `/dev/<name>` exists: such a path is an ordinary path of the file system (thin-layers). *Rejected:* a
mount table (no second file system exists).

**D13. Blocking.** A call blocks in littlefs or, on the console, in `kw_serial_read()` / `kw_serial_write()`, on the caller's stack. There is no `O_NONBLOCK` (thin-layers): a file does not block, and console input with a time-out is `kw_serial_read()`.
*Rejected:* a file-system worker thread with one big stack (BR
8.24): about 200 B of code, 2.2 KB of RAM always, two switches per call; it pays only from the second thread that uses files. *Cost:* a thread
that uses littlefs paths needs a 2,304-byte stack (BR 5: 1,416 to 1,544 B below `kw_fs_open` / `rename` on Cortex-M3 [P], more on Cortex-M0). The same holds for a firmware thread that loads, unloads or reaps modules when `KW_CFG_POSIX_FILES > 0`, or when a module may keep a `kw_file_t` of its own (`kw_fs_purge()`): the purge closes files in that thread (1,376 B below `kw_fs_close()` on Cortex-M0 [R]). No file of the
loader is open meanwhile: it reaps before it opens the module file (MS 4.7; IP-11). The system work queue is such a thread when `KW_CFG_RECOVERY` unloads modules on it (`systems.md` 5; IP-3).

**D14. No `FILE` objects and no buffer.** Formatted output is built in a 32-byte buffer on the caller's stack, which is not cleared (thin-layers), and written in pieces; output of
two threads can interleave at that size. `stdin stdout stderr` are the constants `(FILE *)1, 2, 3`; `fprintf(f, ...)` is the macro
`dprintf(fileno(f), ...)`. The stream calls of ordinary small programs (`fopen` .. `ftell`) are inline functions of the SDK's `stdio.h` over
descriptors: `FILE *` = descriptor + 1; no `feof` / `ferror` / `ungetc`. *Rejected:* a buffer per module (flush at exit and at kill, `_exit`
would differ). *Cost:* 0 B of RAM; about 380 B of wrappers around the formatter (section 7).

**D15. One formatter for shell and POSIX: `kw_vfmt()` in `lib/utils/kw_fmt.c`** (component `fmt`), the shell's core moved and completed:
(thin-layers: it fills a buffer, `struct kw_fmt_out`, and calls a function only when the buffer is full, 3.4)
`%d %i %u %x %X %c %s %p %%`, flags `-` and `0`, width and `.precision` (for `%s`) as digits or `*`, lengths `l z h hh` (same size as `int`),
`ll` only with `KW_CFG_FMT_LL`. `%05d` of -42 prints `-0042` (the shell printed `00-42`). An unknown conversion ends argument processing: the
rest of the format is copied literally (the shell dropped it). No floating point, and none can be added from outside: `kw_add_module()` links no C library and
`printf` is an export of the firmware. A program prints the integer and the fraction part with two `%d`. `kw_vfmt()` needs 128 B of stack [P] (3.4). *Cost:* 664 / 710 B [P] + about 60 [E] instead of the shell's 536: net about +190 / +235 in an image that
has the shell.

**D16. Time.** `clock_gettime()` reads `kw_time_us()`; `CLOCK_REALTIME` = `CLOCK_MONOTONIC` = time since start (there is no wall clock).
Seconds come from a 46 / 50-byte shift-and-subtract division [T], not from the compiler's 64-bit helper (564 / 752 B, MS 3.6). Sleeps round up
to ticks and add one tick, because `kw_thread_sleep(n)` may end up to one tick early (BR trap 13); `rem` is set to 0. The absolute time of a timed wait is converted with the same rounding and a clamp (4.4). *Cost:* 312 / 282 B [P].

**D17. `malloc` is code of the module, not of the firmware.** A program that wants a heap defines `KW_HEAP_BYTES` and includes
`<kw/heap_impl.h>` in ONE source file: a first-fit allocator over a static array in its own `.bss` (`malloc free calloc realloc`, 192 / 150 B for
the first three [T]). *Reason:* the heap dies with the module; a wild `free()` damages only the program (the kernel's `kw_heap_free()` calls
`kw_fatal_hook(3)`, BR trap 4); under isolation a privileged allocator over memory the program can write is not safe (BR trap 28), so this is the
only form that is the same with isolation on and off; the header of the module file needs no heap size. *Rejected:* `kw_heap` wrappers in the
firmware (about 110 B, all three problems); newlib-nano's (616 / 588 B + 96 B [P]). *Cost:* 0 B in the firmware.

**D18. Threads and synchronisation (optional): 4-byte handles into two firmware pools; every object is built on `kw_sem_t`.** A mutex is a
binary semaphore, a condition variable a semaphore plus a count of waiters. *Reason:* a thread that ends, is killed or faults while it "holds" a
POSIX mutex leaves no kernel mutex behind: `kw_thread_exit()` with a contended kernel mutex is `kw_fatal_hook(2)` (BR trap 3) and
`kw_thread_scan_range()` never aborts a thread that owns one (AL 4.11), so a program could otherwise halt the system or make itself unkillable.
Handles keep kernel layouts out of the module (USER: a module survives a firmware rebuild) and out of memory the program can write.
The caller provides the stack (`pthread_attr_setstack()`); the thread object comes from the pool. *Rejected:* kernel objects embedded in the
POSIX types (636 / 620 B [P], but layouts in every module and invalid under isolation); stacks from a firmware pool (they must lie in the
program's memory). *Cost:* 810 / 766 B [P, handle variant]; no priority inheritance, no recursive or error-checking mutex;
`pthread_create(&t, NULL, ...)` fails with `EINVAL`; RAM `KW_CFG_POSIX_THREAD_MAX` x 176 + `KW_CFG_POSIX_SYNC_MAX` x 36.

**D19. End of a program** (thin-layers). `exit(n)` = `_exit(n)`: the main thread closes the files of the program itself, also while threads of `pthread_create()` still live (IP-10: a file is committed at its close, and the release of the block may come
much later), then `kw_mod_exit(n)`. Such a thread gets `EBADF` afterwards and goes on until the program is reaped. Returning
from `main()` is `exit()`. `abort()` is `exit(134)`. What is still open when a program is killed, faults or is unloaded is closed by
`kw_posix_purge()` in the unload protocol (SH 16) once no thread of the program is left; while one lives the purge closes nothing. `close()` while another thread is inside `read()` waits for the file system's mutex and then closes; a reader that comes later
gets `EBADF`. `exit()` in a thread made by `pthread_create()` ends that thread only; the program ends with its main thread
(MS: "ended" = main thread dead). The purge closes files itself, so it can wait for the file system's mutex and take one file-system operation per file, and `KW_CFG_MOD_KILL_WAIT_MS` does not bound it. Without `KW_CFG_MODULES` there are no programs: `exit()` ends the calling thread, and purge and the process calls are not compiled. *Cost:* in D9.

**D20. Void (thin-layers).** There is no `ioctl()`, no `sys/ioctl.h`, no `kw/ioctl.h` and no `kw/ioctl/<class>.h` (CR-BC-1 and CR-BC-2 are void). What was a command is a function of the class (thin-layers.md 2.4).

### 1.2 Isolation (`KW_CFG_USERSPACE`)

**D21. What isolation promises.** A program runs unprivileged. It can write only its own data, `.bss` and stacks, read and execute its own text and
the loaded firmware image (code and constants in code RAM), and reach nothing else: no kernel or driver RAM, no other module's RAM, no
peripheral, no system register. It enters the kernel only through gates, which check every pointer against the program's memory. A fault in it
kills the program and nothing else. Not promised: secrecy of the firmware's code and constants; fairness (a program can loop at its priority);
protection of a program from itself beyond read-only text and a stack guard; anything for driver modules, which run privileged and are trusted.
*Reason:* the owner asked for protection of the system from a faulty program, at near-zero cost when off.

**D22. Off = absent.** With `KW_CFG_USERSPACE=0` none of this exists: no gate table, stub, SVC handler, MPU code, validation, kernel stack, no
field in any structure, no padding in a module's block; the loader resolves imports with `kw_export_find()`. What the option's mere existence
costs a firmware without it is 0 B (a tool test greps the linked image for the symbols). Design consequences that are paid without it: handles
instead of embedded objects in the thread option (+174 / +146 B [P], D18) and `errno` behind `__errno()` (standard anyway).

**D23. CPU support is a build-time property.** `KW_CFG_USERSPACE=1` is an `#error` on Cortex-M0 (no unprivileged mode, no MPU [V BR 2.4]) and on
a chip whose `kw_soc.h` does not define `KW_SOC_HAS_MPU` (the foundations' form: defined or not, never a value; a derivative without MPU says
`#undef`). The two rules stand in `kw_arch_cpu.h` of `arch/arm` and `arch/riscv`, beside AL's rule for `KW_CFG_MPU_STACK_GUARD`, because
`kw_config.h` sees neither `kw_soc.h` nor the CPU kind; `arch/sim` has none. RISC-V also needs `KW_SOC_PMP_ENTRIES >= 5`. It works on Cortex-M0+ with the unprivileged extension
and MPU (PMSAv6), Cortex-M3 / M4 / M7 with MPU (PMSAv7) and RV32 with U-mode and PMP. At start every core checks `MPU_TYPE.DREGION >= 8`, else
`kw_fatal_hook(5)`. *Rejected:* running programs privileged behind the same gates when the chip cannot isolate (a false promise, and the gate
path would be the only thing tested); refusing only at load time.

**D24. The same module file runs both ways.** A program's import slots are filled by `kw_syscall_gate_find()` instead of `kw_export_find()`
(MS D24). A native name may be a gate, too: a class function once its area writes the line (SPEC `dev:CLASS`, buffers by their length, class `gate:kw`; 3.8; IP-2). An isolated program uses devices of built-in drivers only, so it needs no reference and no look at the state: `kw_dev_get()`, `kw_dev_put()`,
`kw_dev_state()`, `kw_dev_is_ready()` and `kw_dev_error()` are denied; it asks for its device with `kw_dev_find()`. Every export has one of four classes, written in `*.gates` files beside the sources of its component: **gate** (the slot gets the address of a 4-byte
stub `svc #n; bx lr` in firmware text; RISC-V `li t0, n; ecall; ret`), **pure** (the slot gets the function itself: it runs unprivileged from
firmware text and touches only its arguments and its stack: `mem* str*`, `snprintf`, the compiler's helpers), **ufn** (a second entry of the same
function whose I/O goes through gate stubs: `printf` and its family, so the formatter reads the program's `%s` pointers with the program's
rights, BR trap 30), **denied** (a line `deny NAME`; today every native `kw_*` call: a strong import fails the load with `KW_ENOSYM`; the same file loads unisolated). `scripts/kwgate.py`
generates stubs and tables and refuses a gate whose prototype does not fit four register arguments or whose pointer parameter has no check; every exported name of an image with `KW_CFG_USERSPACE=1` stands in exactly one `*.gates` file, one that no program may use as `deny NAME`; a name in none or in two is a build error (13:25; 3.8). The number of a gate is the position of its stub.
*Rejected:* gates for `memcpy` and friends (two exceptions per call); privileged `printf` with checks of every `%s` (BR trap 30, and the argument
list lies on the user stack); a run-time mode flag in the slot. *Cost:* 4 B per gate stub, 8 B per gate descriptor, 8 B per key of the second
table.

**D25. Service context: a privileged continuation of the calling thread on a kernel stack of its own** (Zephyr's style, BR 2.4). The SVC handler
only swaps the thread onto its kernel stack, clears `CONTROL.nPRIV` and returns into `kw_user_dispatch()`; that runs as ordinary privileged
thread code, so every call may block, be preempted and migrate; a second SVC returns to the program. *Rejected:* services inside the SVC handler
(nothing may block there: `kw_arch_in_isr()`); a mix (two paths to test). *Cost:* two exception entries per call; per thread a kernel stack of
`KW_CFG_USER_KSTACK_SIZE` bytes (768, or 2,304 with littlefs files) in kernel memory; the kernel's `stack_base` / `stack_size` of such a thread
describe the KERNEL stack, so the magic word, the stack guard, the overflow inference and the kill path of the fault handler (BR traps 4, 24, 26)
keep working on memory the program cannot write. The guard below that stack is not optional (13:25): 768 bytes overflowed silently once files were used, into the
`struct kw_uhead` and thread object below it. On Arm an isolating image therefore has `KW_CFG_MPU_STACK_GUARD=1` (`#error` otherwise, section 5); region 0 holds the first
32-byte block of the kernel stack of the running user thread read-only (AL 4.15), so the first write below it is a fault that names the thread (test U15).

**D26. Arguments are checked by a table, and what the kernel interprets is copied first.** One description byte per argument: number, path
string (copied into the kernel stack, at most `KW_CFG_USER_PATH_MAX`), small input structure (copied), output structure, buffer with its length
in another argument (thin-layers: no ioctl argument). A bad pointer
is `EFAULT` in the failure form of the call itself (-1 and `errno`; the error number for `pthread_*`; NULL and `errno` for `opendir`; `KW_EINVAL` for a native function: one of four styles per gate), not a kill; a bad gate number kills. A pointer through which the kernel stores words (output structures, handles) must be a multiple of 4, else `EFAULT`: an unaligned word access in the privileged continuation would be a kernel fault and halt the system. A buffer of length 0 is neither checked nor touched. The handler takes the gate number from the ADDRESS of the stub that made the call (the stacked pc, compared only), never from memory the program can write; an `svc` anywhere else kills. *Reason:* generated wrappers would cost about 1.1 KB [E BR 5]; the interpreter is
412 / 404 B [T] + 8 B per gate. Copies close the check-then-use race against another thread of the program (BR trap 29). *Rejected:* `LDRT` /
`STRT` (ARMv7-M only), `mstatus.MPRV` (RISC-V only).

**D27. Memory regions.** Arm MPU, highest number wins: 0 kernel stack guard (AL), 1-2 and 7 loaded firmware image in code RAM (read, execute; 7 is its fine-grained tail, so that the module arena can start less than 1/64 of the region size behind the image and no module lies under a static region, 4.9), 3-5 the
running program (text: read, execute; data, `.bss`, stacks: read, write, never execute), 6 a 32-byte no-access guard at the base of the running
thread's user stack. Privileged code keeps the background map (`PRIVDEFENA`) and is given full access by every program region, so a
kernel thread runs unchanged whatever regions a core still holds; only a switch TO a user thread of another program writes regions. RISC-V PMP:
entries 0-1 firmware image, 2-4 text and data of the program (TOR), no stack guard. *Rejected:* one read-write-execute region per program (one
region less, no rule for the file, but a program can overwrite its code and execute data).

**D28. Layout inside the single block of MS** (`[kernel part][image][bss][stack]`): the loader places the image so that the END of its text lies on
the grid of the regions, rounds the two ends outwards into padding of the same block, and keeps a red zone below the first writable byte, because
the switch handler pushes 32 B (100 B in FPU builds) below a user frame with handler rights (BR trap 24). PMSA regions have a size of 2^k and eight equal sub-regions;
text and data together need at most three regions [T: 164,430 layouts checked]. *What isolation requires of the module format:* the text part
must be a multiple of the image's alignment (`kwmod.ld` aligns `__kwm_text_end` to the larger of 8 and the image's own alignment, and `kwmod.py pack` refuses a program for which that does not hold, so a file that builds loads both ways: at most 4 B per module file, more only with objects aligned above 8; CR-MS-4). Nothing
else changes in the file; all padding exists only in a firmware with the option. *Cost:* the grid is 1/8 of the region size, so a program's
block grows by up to 3/8 of that size (typically 0.3 to 0.7 KB for a 2 to 4 KB program, worst case 71 % [T]); PMP has a 4-byte grid and no such loss.

**D29. Faults and kills.** A fault taken from unprivileged thread mode never reaches `kw_fault_hook()`'s default (halt). The fault handler
reports it (`kw_user_fault_hook()`), marks the process killed and returns into the faulting thread itself, now privileged on its empty kernel
stack, in `kw_user_kill_self()`. That function is ordinary thread code and ends the WHOLE program: `kw_thread_scan_range(.., 1)` over the
program's block and over its pool threads aborts every other thread that holds no kernel mutex (also a main thread blocked in `sem_wait()`
for something the faulting thread should have done); a thread that holds one is inside a system call and ends when that call returns; then
the caller ends itself. The main thread is dead after that, so the program shows `EXITED` with code -128 (`KW_MOD_KILLED`) and is reclaimed
by the loader's reaping like any ended program (who reaps: MS 3.1, `kw_mod_reap()`; IP-10). With `KW_CFG_RECOVERY` the fault is recorded (`kw_user_fault_hook()` of `systems.md` 4.4; IP-3). A bad gate number takes the same path. *Rejected:* AL's kill path alone (only the faulting
thread ends; a main thread that waits for it waits for ever, and with it the shell's `run`); a work item (there is no system work queue:
a queue and its stack only for this). A fault in the privileged continuation is a kernel fault, as before.

**D30. FPU builds switch lazy stacking off** (`FPCCR.LSPEN = 0`) when the option is on: an exception from a thread that uses the FPU stores the
whole frame at once, with that thread's rights, so no deferred store can fault later inside the kernel with stale state (BR 2.4). The SVC path
saves `s16-s31` of the program across a call. PendSV keeps EXC_RETURN of a preempted thread on that thread's stack, which for a thread preempted in user mode is memory of the program: with the option it takes only bit 4 from the saved word (CR-AL-5). *Cost:* 18 more words stored on every interrupt of an FPU-using thread; 64 B per user thread.

**D31. Derived chips and boards (FRAME 8a).** Nothing here names a chip: the layer asks for `KW_DT_CONSOLE`, `KW_DT_CODE_RAM_*`,
`__kw_code_free_start`, `KW_SOC_HAS_MPU`, `KW_SOC_MPU_RAM_ATTR`, `KW_SOC_PMP_ENTRIES`, `KW_SOC_PMP_GRAIN`. A derivative without console gets the
null device as descriptors 0, 1, 2 (thin-layers); one with another memory size gets other region values from the same
code; one without MPU (`#undef KW_SOC_HAS_MPU`) cannot set the option; one that switches an option of this area off loses the matching
export lines, which stand inside the same `#if` as their functions (thin-layers), without a change in the `CMakeLists.txt` it shares with its base board (6.5). *Chip revisions
and errata:* the cores are unknown, so no erratum is known and none is worked around. A revision states its difference in its own
`kw_soc.h` and inherits the rest: another number of MPU regions or PMP entries is read at start (`MPU_TYPE`, probe of `pmpaddr0`), other
memory attributes are `KW_SOC_MPU_RAM_ATTR`, and a future `KW_SOC_ERRATUM_<id>` flag would be tested in exactly three places, all in
architecture files: SVC entry and return (`kw_arm_user_asm.S`), the region load (`kw_arm_user_load()`: order of the writes, barriers) and
`kw_arch_user_core_init()`. A program file depends on CPU kind and export keys only, so it runs on every derivative, isolated
or not (6.3; 6.4, U11).

## 2. Files

C = create, M = modify. Nothing is deleted or renamed.

| | Path | Content |
|---|---|---|
| C | `include/kw/posix_abi.h`, `include/kw/posix.h` | 3.1, 3.2 |
| C | `include/kw/fmt.h`, `lib/utils/kw_fmt.c` | `kw_vfmt()`; component `fmt` in `lib/utils/CMakeLists.txt` |
| M | `subsys/shell/kw_shell.c` | `kw_shell_printf()` calls `kw_vfmt()`; `put_num()` and its loop go |
| C | `lib/posix/CMakeLists.txt`, `cmake/kw_posix.cmake` (only `kw_user_gates()`; thin-layers) | 3.9 |
| C | `lib/posix/kw_posix_fd.c` | file slots, console, the five descriptor calls of tier 1 (thin-layers) |
| C | `lib/posix/kw_posix_tier2.c` | `fsync fstat isatty`, with files `mkdir rmdir rename` (`KW_CFG_POSIX_TIER2`); `perror` lies in `kw_posix_stdio.c` beside its ufn entry |
| C | `lib/posix/kw_posix_file.c` | littlefs side: flags, the file hooks, `unlink stat` (`KW_CFG_POSIX_FILES > 0`) |
| C | `lib/posix/kw_posix_stdio.c`, `kw_posix_time.c` | 4.3, 4.4 |
| C | `lib/posix/kw_posix_proc.c`, `kw_posix_int.h` | processes, errno, result table, `exit abort getpid`, purge; the interface between the sources of the component (3.2) |
| C | `include/kw/posix_proc.h` | `struct kw_px_proc` and the errno helpers, for `lib/posix`, `subsys/user` and `arch/` (3.2); firmware only |
| C | `lib/posix/kw_posix_thread.c`, `kw_posix_dir.c` | the two optional parts |
| C | `lib/posix/kw_posix_abi.c` | target only, no code: static assertions (standard names = `KW_` names; sizes and offsets of D4) |
| C | `lib/posix/include/` | the headers of 3.3 except the two of libc |
| C | `include/kw/heap_impl.h` | 4.12; in `include/kw/`, which the export step copies as a whole (D3) |
| M | `lib/libc/` | `include/string.h` (M), `include/stdlib.h` (C), `string.c` (+ `strrchr strnlen`), `stdlib.c` (C: `strtol strtoul atoi`) |
| - | export lines of the group `posix` in the sources of `lib/posix`, of `libc` in `lib/libc` | 3.5 (thin-layers: no `*.exp`) |
| C | `lib/posix/*.gates`, `lib/libc/*.gates`, `lib/libgcc_armv6m.gates`, `lib/libgcc64.gates`, `lib/libgcc64s.gates` | 3.8 |
| C | `drivers/flash/flash.gates`, `drivers/flash/flash_gate.c` | (nor-user) thirteen gates, eleven services; owned by the flash area |
| C | `*.gates` beside the sources of every other component that exports (`kernel/`, `drivers/core/`, `drivers/<class>/`, `subsys/*/`) | the `deny` lines of its names, or their gates; owned by the area of the component (3.8; 13:25) |
| C | `include/kw/user.h`, `subsys/user/CMakeLists.txt`, `subsys/user/kw_user.c` | isolation, architecture-neutral (component `user`) |
| C | `arch/arm/kw_arm_user.c`, `kw_arm_user_asm.S` | 4.7, 4.9 |
| C | `arch/riscv/kw_riscv_user.c`; M `arch/riscv/kw_riscv_trap.S`, `arch/riscv/include/kw_arch_cpu.h` | 4.11 (not compiled); the structures of 3.7 and the `#error` rules of section 5 |
| C | `arch/sim/kw_sim_user.c`; M `arch/sim/include/kw_arch_cpu.h` | host stand-ins of the `kw_arch_user_*` calls (grid 32, no protection); the two structures of 3.7 |
| C | `scripts/kwgate.py` | 3.8 |
| M | `include/kw/kw.h`, `kernel/kw_kernel.c` | CR-AL-1 |
| M | `subsys/module/kw_module.c`, `scripts/kwmod.ld`, `scripts/kwmod.py`, `cmake/module.cmake`, `samples/modhost/main.c` | CR-MS-1 to -4, -6 |
| M | `include/kw/kw_fs.h`, `subsys/fs/kw_fs.c`, `kw_fs_shell.c`, the module shell, their tests | CR-FS-1 |
| M | `include/kw/kw_arch.h`, `arch/arm/include/kw_arch_cpu.h`, `arch/arm/kw_arm_fault.c`, `kw_arm_boot.c` (it holds `kw_arch_start()`), the source of PendSV | declarations of 3.7; CR-AL-2, -3, -5; the `#error` rules of section 5 |
| M | `include/kw/kw_config.h` | section 5 under `/* ==== posix-isolation ==== */`; the two "not implemented" `#error` lines go |
| C | `samples/modules/hello_posix.c`, `cat_app.c`, `threads_app.c` | example programs with a plain `main()` |
| C | `tests/subsys/posix/`, `tests/subsys/user/` | host tests, model devices, bindings, overlay (6.1, 6.2) |
| C | `tests/tools/test_kwgate.py`, `test_posix_abi.py`, `test_posix_sdk.py` | tool tests |
| C | `tests/emu/test_posix_m0.py`, `test_user_m0p.py`, `tests/target/posix/`, `tests/target/user/` | programs on `scripts/kwemu` (6.3, 6.4) |
| C | `doc/posix.md` | guide: writing a program, tiers, limits, isolation |

## 3. Interfaces

### 3.1 `include/kw/posix_abi.h`

```c
#include <stdint.h>
#include <stddef.h>
#include "kw/cpu_kind.h"

/* Numbers, types and layouts that the firmware and user programs must agree on: those of newlib 4.4
 * for 32-bit Arm. The standard headers of the SDK define the standard names from these. A changed
 * value breaks every program: the const rules of the group posix (3.5) put them into the export keys.
 * include/kw/kw_fs.h has other names for its own flags: KW_FS_O_*, KW_FS_SEEK_*, struct kw_fs_dirent (CR-FS-1). */

/* ---- open flags: second argument of open() ---- */
#define KW_O_RDONLY     0x0000
#define KW_O_WRONLY     0x0001
#define KW_O_RDWR       0x0002
#define KW_O_ACCMODE    0x0003
#define KW_O_APPEND     0x0008  /* littlefs file: every write goes to its end */
#define KW_O_CREAT      0x0200  /* littlefs file: create it if it is missing */
#define KW_O_TRUNC      0x0400  /* littlefs file: cut it to length 0 */
#define KW_O_EXCL       0x0800  /* with KW_O_CREAT: fail with EEXIST if it exists */
#define KW_O_USER_MASK  0x0E0B  /* every bit open() accepts (thin-layers: no KW_O_NONBLOCK, no bits of a descriptor layer) */

#define KW_SEEK_SET 0  /* lseek(): from the start */
#define KW_SEEK_CUR 1  /* from the present position */
#define KW_SEEK_END 2  /* from the end */
#define KW_CLOCK_REALTIME   1  /* both clocks: time since the system started */
#define KW_CLOCK_MONOTONIC  4
#define KW_S_IFMT   0170000  /* st_mode: mask of the type */
#define KW_S_IFCHR  0020000  /* the console */
#define KW_S_IFDIR  0040000  /* a directory */
#define KW_S_IFREG  0100000  /* a file */
#define KW_DTYPE_DIR 4  /* struct kw_dirent.d_type (DT_DIR) */
#define KW_DTYPE_REG 8  /* (DT_REG) */
#define KW_PTHREAD_CREATE_DETACHED 0
#define KW_PTHREAD_CREATE_JOINABLE 1
#define KW_PX_STATIC_INIT 0xFFFFFFFFu  /* PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER: created at first use */
#define KW_EXIT_ABORT 134  /* exit code of abort() */

/* ---- errno values: one line  #define KW_PX_<name> <value>  each; errno.h defines <name> from it ----
 * EPERM 1  ENOENT 2  ESRCH 3  EINTR 4  EIO 5  ENXIO 6  E2BIG 7  ENOEXEC 8  EBADF 9  ECHILD 10  EAGAIN 11
 * ENOMEM 12  EACCES 13  EFAULT 14  EBUSY 16  EEXIST 17  EXDEV 18  ENODEV 19  ENOTDIR 20  EISDIR 21  EINVAL 22
 * ENFILE 23  EMFILE 24  ENOTTY 25  EFBIG 27  ENOSPC 28  ESPIPE 29  EROFS 30  EPIPE 32  EDOM 33  ERANGE 34
 * EDEADLK 45  ENOSYS 88  ENOTEMPTY 90  ENAMETOOLONG 91  ETIMEDOUT 116  ENOTSUP 134  EOVERFLOW 139  ECANCELED 140 */

/* ---- types ---- */
typedef int             kw_ssize_t;  /* ssize_t */
typedef long            kw_off_t;  /* off_t: 32 bits on a target */
typedef long long       kw_time_t;  /* time_t: 64 bits */
typedef unsigned long   kw_clockid_t;  /* clockid_t */
typedef unsigned long   kw_useconds_t;  /* useconds_t */
typedef unsigned long   kw_mode_t;  /* mode_t */
typedef int             kw_pid_t;  /* pid_t */
typedef uint32_t        kw_px_handle_t; /* pthread_t, pthread_mutex_t, pthread_cond_t, sem_t: 0 is never a valid handle */

/* On a target the tags are the standard ones, so that a prototype with `struct timespec *` in an SDK
 * header and the firmware's own with `struct kw_timespec *` are the same type (the export step
 * compares them). On the host they stay apart from the host's C library. */
#if KW_CPU_KIND != KW_CPU_KIND_HOST
#define kw_timespec timespec
#define kw_stat     stat
#define kw_dirent   dirent
#endif

struct kw_timespec {  /* 16 bytes */
    kw_time_t tv_sec;  /* seconds */
    long      tv_nsec;  /* nanoseconds, 0 .. 999999999 */
};
struct kw_stat {  /* 88 bytes on a target. Filled: st_mode, st_nlink, st_size; all else is 0 */
    short          st_dev;
    unsigned short st_ino;
    kw_mode_t      st_mode;  /* KW_S_IFREG, KW_S_IFDIR or KW_S_IFCHR; no permission bits */
    unsigned short st_nlink;  /* 1 */
    unsigned short st_uid, st_gid;
    short          st_rdev;
    kw_off_t       st_size;  /* bytes; the console: 0 */
    struct kw_timespec st_atim, st_mtim, st_ctim;
    long           st_blksize, st_blocks;
    long           st_spare4[2];
};
struct kw_dirent {  /* 72 bytes, alignment 4: the kernel stores into it, and what it stores words into must be word aligned (D26) */
    uint32_t d_ino;  /* 0: littlefs has no file numbers. A 32-bit member: size and alignment are the same on the host */
    uint8_t d_type;  /* KW_DTYPE_REG or KW_DTYPE_DIR */
    char    d_name[64];  /* NUL terminated; KW_CFG_FS_NAME_MAX must be <= 63 with KW_CFG_POSIX_DIR */
};
struct kw_px_dir;  /* DIR. Never defined: a DIR * is the number 1..KW_CFG_POSIX_DIRS */
struct kw_pthread_attr {  /* pthread_attr_t: 32 bytes on a target, newlib's layout */
    int   is_initialized;  /* 1 after pthread_attr_init() */
    void *stackaddr;  /* lowest address of the stack; mandatory */
    int   stacksize;  /* bytes, mandatory: >= 256 and >= KW_ARCH_STACK_MIN_WORDS x 4 + 48 of the firmware (336 on FPU kinds) */
    int   contentionscope, inheritsched, schedpolicy, schedparam;  /* not used */
    int   detachstate;  /* KW_PTHREAD_CREATE_JOINABLE (default) or _DETACHED */
};
```

### 3.2 `include/kw/posix.h`

```c
#include <stdarg.h>
#include "kw/posix_abi.h"
#include "kw/kw_config.h"

/* Rules for every call below unless its comment says otherwise.
 * - Context: thread only. Never from an interrupt handler, with interrupts masked or with a spinlock
 *   held: a call that would have to wait there fails with EPERM, and errno of a handler is the
 *   interrupted thread's.
 * - Failure: the result is -1 and the calling thread's errno holds the reason. errno is never set to 0.
 * - A descriptor belongs to the process of the thread that opened it (a program, or 0 = the firmware).
 *   Only threads of that process may use it; for all others the number is EBADF. 0, 1 and 2 are
 *   shared by everybody.
 * - A thread made with the native kw_thread_create() is a firmware thread (process 0), also when a
 *   program made it. Threads of a program are made with pthread_create().
 * - A pointer to a structure or a handle must be aligned as C requires (a multiple of 4).
 * - Several threads may use one file: one after the other, the position is shared. A close() beside a
 *   read() of the same number in one process is the race that POSIX leaves to the process (thin-layers).
 */

/* ---- set-up (firmware) ---- */
/* Put descriptors 0, 1, 2 on the console (KW_DT_CONSOLE) and mark every file slot free. Call once, from
 * the first thread, after kw_dev_init(1). KW_OK (INT-07: nothing is started, nothing can fail). On a board
 * without console 0, 1, 2 are the null device (write returns len, read returns 0); on a console whose probe
 * failed, or whose loadable driver is not there, write returns len and read ENODEV; both work as soon as the
 * driver is (IP-4). What arrived before the first read is delivered. "\n" is sent as CR LF; a CR read from 0 arrives as LF; nothing is echoed. (thin-layers) */
int kw_posix_init(void);
/* Put descriptors 0, 1, 2 on another serial device, or on the null device (dev == NULL). KW_OK; KW_ENODEV:
 * dev is not ready, the old console is kept (INT-07). Thread; not while another thread is inside a call on
 * 0, 1, 2. */
struct kw_device;
int kw_posix_console(const struct kw_device *dev);
/* Paths are files of kw_fs_root(): the firmware mounts a file system and names it with kw_fs_set_root() of
 * kw/kw_fs.h; without one every path is ENOENT. This layer has no call for it (13:25). */

/* ---- descriptors: fcntl.h, unistd.h, sys/stat.h ---- */
/* Open a file of the root file system, kw_fs_root() ("a/b" and "/a/b" are the same file; a device has no path,
 * thin-layers). flags: one of KW_O_RDONLY / _WRONLY / _RDWR, plus KW_O_CREAT, _EXCL, _TRUNC, _APPEND. A
 * third argument (mode) is ignored. Returns the lowest free descriptor (>= 3).
 * EINVAL flags; ENOENT no such file, empty path, no file system; ENFILE no free slot (the pool is one for the
 * whole system, so never EMFILE; 13:25); EEXIST;
 * ENOSPC; EIO; ENAMETOOLONG (isolation: path longer than KW_CFG_USER_PATH_MAX - 1). */
int kw_posix_open(const char *path, int flags, ...);
/* Close the file and give the descriptor back. Waits for a thread that is inside a call on it (the file
 * system's mutex). A file's data reaches the medium here, so close() can fail (ENOSPC, EIO) and may
 * block. 0, 1, 2: returns 0, does nothing. EBADF. */
int kw_posix_close(int fd);
/* Read up to len bytes. Returns the count (1..len), or 0 at the end of a file or when len is 0 (buf is
 * then not touched, by write() neither). A file fills buf unless it ends; the console waits for at least
 * one byte. EBADF (also: opened write-only); ENODEV the console is suspended, failed or without driver; EIO;
 * EFAULT (isolation). */
kw_ssize_t kw_posix_read(int fd, void *buf, size_t len);
/* Write len bytes. Returns the count written. Console: len, also while it is suspended or failed (nothing
 * is sent then) and on the null device. EBADF (also: opened read-only); ENOSPC; EIO; EFAULT. */
kw_ssize_t kw_posix_write(int fd, const void *buf, size_t len);
/* Set the position for read and write. whence: KW_SEEK_SET, _CUR, _END. Returns the new position; EINVAL
 * before the start, or whence; ESPIPE 0, 1, 2; EBADF. */
kw_off_t kw_posix_lseek(int fd, kw_off_t off, int whence);
#if KW_CFG_POSIX_TIER2
/* All written data is on the medium. 0; EBADF; EINVAL 0, 1, 2, console or null device (13:25); EIO; ENOSPC. */
int kw_posix_fsync(int fd);
/* Describe an open descriptor: struct kw_stat above. 0; EBADF; EFAULT. */
int kw_posix_fstat(int fd, struct kw_stat *st);
/* 1 for 0, 1, 2 with a console; else 0 with errno ENOTTY or EBADF. */
int kw_posix_isatty(int fd);
#endif
#if KW_CFG_POSIX_FILES > 0
/* Remove a file or an empty directory. 0; ENOENT; EBUSY the directory is not empty; EIO; EINVAL. */
int kw_posix_unlink(const char *path);
/* Describe a path: a file or a directory. 0; ENOENT; EIO. */
int kw_posix_stat(const char *path, struct kw_stat *st);
#endif
#if KW_CFG_POSIX_TIER2
/* Write "<s>: error <errno>\n" to descriptor 2 (no message texts in the firmware). */
void kw_posix_perror(const char *s);
#if KW_CFG_POSIX_FILES > 0
int kw_posix_mkdir(const char *path, kw_mode_t mode);  /* mode ignored. 0; EEXIST; ENOENT; ENOSPC; EIO */
int kw_posix_rmdir(const char *path);  /* as kw_posix_unlink() */
int kw_posix_rename(const char *from, const char *to);  /* replaces `to` if it exists. 0; ENOENT; EBUSY; EIO; ENOSPC */
#endif
#endif

/* ---- errno.h ---- */
/* Address of the calling thread's errno. Never fails. Thread context. */
int *kw_posix_errno(void);

/* ---- stdio.h: formats and limits in kw/fmt.h ---- */
/* Format to descriptor fd in pieces of 32 bytes. Returns the number of characters written, or -1 with
 * the errno of the failed write. */
int kw_posix_vdprintf(int fd, const char *fmt, va_list ap);
int kw_posix_dprintf(int fd, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int kw_posix_vprintf(const char *fmt, va_list ap);  /* to descriptor 1 */
int kw_posix_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* Format into buf, at most size - 1 characters and a NUL (size 0: nothing is stored). Returns the
 * length the whole text has. Never fails. Any context that has about 190 bytes of stack [R]: too much
 * for a device handler of the small profile (184 bytes). */
int kw_posix_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int kw_posix_snprintf(char *buf, size_t size, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int kw_posix_puts(const char *s);  /* s and "\n" to descriptor 1. 0 or more; -1 (EOF) */
int kw_posix_putchar(int c);  /* one byte to descriptor 1. c as unsigned char; -1 (EOF) */
int kw_posix_getchar(void);  /* one byte from descriptor 0, waits for it. 0..255; -1 (EOF) at end or error */

/* ---- time.h, unistd.h ---- */
/* Time since the system started, resolution = kw_time_us() (one tick unless the board has a finer
 * clock). clock: KW_CLOCK_MONOTONIC or KW_CLOCK_REALTIME (the same). 0; EINVAL; EFAULT. */
int kw_posix_clock_gettime(kw_clockid_t clock, struct kw_timespec *ts);
/* Sleep at least the given time (rounded up to ticks, plus one tick). *rem, if rem is not NULL,
 * becomes 0: a sleep is never interrupted. 0; EINVAL tv_nsec outside 0..999999999 or tv_sec < 0. */
int kw_posix_nanosleep(const struct kw_timespec *req, struct kw_timespec *rem);
int kw_posix_usleep(kw_useconds_t us);  /* at least us microseconds, any value. 0 */
unsigned kw_posix_sleep(unsigned seconds);  /* at least that long. 0 */

/* ---- stdlib.h, unistd.h ---- */
/* End the calling program: closes its files, also while threads of pthread_create() still live, whose
 * descriptors are EBADF from then on (IP-10); then
 * kw_mod_exit(code) (the code is what kw_mod_wait() and lsmod report). In a thread made by
 * pthread_create() it ends that thread only. In a firmware thread it ends that thread
 * (always, in an image without KW_CFG_MODULES). No return. */
void kw_posix_exit(int code) __attribute__((noreturn));
void kw_posix_abort(void) __attribute__((noreturn));  /* kw_posix_exit(KW_EXIT_ABORT) */
/* Process slot of the caller: 1..KW_CFG_POSIX_PROCS in a program, 0 in a firmware thread. */
kw_pid_t kw_posix_getpid(void);

#if KW_CFG_MODULES  /* ---- for the module loader (SH 16, CR-MS-1); without modules there are no programs ---- */
/* Reserve a process slot for the program whose block starts at base and clear its record. Returns the
 * slot, 1..KW_CFG_POSIX_PROCS; KW_ENOMEM (negative) all slots are taken; KW_EEXIST (negative) base has a slot
 * already (IP-12). Thread. */
int kw_posix_proc_start(const void *base);
/* First statement of a program's main thread: makes the caller a thread of that process. */
void kw_posix_proc_enter(const void *base);
/* Unload protocol (4.2; thin-layers), called in every pass with the block [lo, hi) of a module: removes the
 * pool threads of that PROGRAM that hold no kernel mutex and counts its threads. While one lives it closes
 * nothing and returns their number plus the busy file slots; once none is left it closes every file, frees
 * slots, objects, directories and the process slot, and returns 0. 0 for a block that is no program (a driver
 * module closes what it opened in its exit(): D7). It does not wait for threads, but a close runs here, which can
 * wait for the file-system mutex and write the medium. The calling thread therefore needs the stack of D13 when
 * KW_CFG_POSIX_FILES > 0, and KW_CFG_MOD_KILL_WAIT_MS does not bound an unload (CR-SH16-1). Thread. */
uint32_t kw_posix_purge(uintptr_t lo, uintptr_t hi);
#endif

#if KW_CFG_POSIX_THREADS  /* ---- pthread.h, sched.h, semaphore.h ---- */
/* pthread_* return 0 or an error NUMBER and leave errno alone; sem_* return -1 and set errno.
 * Start fn(arg) in a new thread of the caller's process, at the caller's priority, on the stack that
 * attr names. *th = its handle. EINVAL attr is NULL, not initialised, or its stack is missing, too
 * small (struct kw_pthread_attr) or, isolation, outside the program's memory; EAGAIN no free thread
 * object; EPERM the caller is no thread of a program. */
int kw_posix_pthread_create(kw_px_handle_t *th, const struct kw_pthread_attr *attr,
                            void *(*fn)(void *), void *arg);
/* Wait for a joinable thread to end; *ret (if ret is not NULL) = what it returned or passed to
 * pthread_exit(). Its stack may be reused afterwards. ESRCH no such thread of this process;
 * EINVAL it is detached; EDEADLK it is the caller. */
int kw_posix_pthread_join(kw_px_handle_t th, void **ret);
/* End the calling thread. In a program's main thread: kw_posix_exit(0). */
void kw_posix_pthread_exit(void *ret) __attribute__((noreturn));
kw_px_handle_t kw_posix_pthread_self(void);  /* handle of the caller; 0 in a main or firmware thread */
int kw_posix_pthread_detach(kw_px_handle_t th); /* nobody will join it. 0; ESRCH; EINVAL already detached */
int kw_posix_sched_yield(void);  /* let a thread of the same priority run. 0 */
/* Mutex: not recursive, no owner check, no priority inheritance (D18). attr must be NULL.
 * init: 0; EAGAIN no free object. lock: waits; 0; EINVAL not a mutex of this process (all calls).
 * trylock: 0; EBUSY. unlock: 0; EPERM it is not locked. destroy: 0; EBUSY locked. A mutex with the
 * value KW_PX_STATIC_INIT is created by its first lock / trylock (EAGAIN: no free object). */
int kw_posix_pthread_mutex_init(kw_px_handle_t *m, const void *attr);
int kw_posix_pthread_mutex_destroy(kw_px_handle_t *m);
int kw_posix_pthread_mutex_lock(kw_px_handle_t *m);
int kw_posix_pthread_mutex_trylock(kw_px_handle_t *m);
int kw_posix_pthread_mutex_unlock(kw_px_handle_t *m);
/* Condition variable. attr must be NULL. init: 0; EAGAIN no free object. Every call: EINVAL not a
 * condition (or mutex) of this process. wait: unlocks m, waits for a signal, locks m again; 0; it may
 * return without a signal (callers loop on their condition). timedwait: abs is a time of
 * KW_CLOCK_REALTIME; 0, or ETIMEDOUT when it has passed (m is locked again in both cases); EINVAL abs.
 * signal wakes one waiter, broadcast all; both return 0, also when nobody waits. */
int kw_posix_pthread_cond_init(kw_px_handle_t *c, const void *attr);
int kw_posix_pthread_cond_destroy(kw_px_handle_t *c);  /* 0; EBUSY threads wait on it */
int kw_posix_pthread_cond_wait(kw_px_handle_t *c, kw_px_handle_t *m);
int kw_posix_pthread_cond_timedwait(kw_px_handle_t *c, kw_px_handle_t *m, const struct kw_timespec *abs);
int kw_posix_pthread_cond_signal(kw_px_handle_t *c);
int kw_posix_pthread_cond_broadcast(kw_px_handle_t *c);
/* Counting semaphore. pshared is ignored (always within the process). value <= 0x7FFFFFFF.
 * init: 0; ENOSPC no free object; EINVAL value. destroy: 0, the object is free again; threads that
 * still wait on it are not woken (undefined in POSIX; here they wait until the program ends). wait: 0.
 * trywait: 0; EAGAIN. timedwait: 0; ETIMEDOUT; EINVAL abs. post: 0; EOVERFLOW. getvalue: 0, *value =
 * the count. Every call: EINVAL not a semaphore of this process. */
int kw_posix_sem_init(kw_px_handle_t *s, int pshared, unsigned value);
int kw_posix_sem_destroy(kw_px_handle_t *s);
int kw_posix_sem_wait(kw_px_handle_t *s);
int kw_posix_sem_trywait(kw_px_handle_t *s);
int kw_posix_sem_timedwait(kw_px_handle_t *s, const struct kw_timespec *abs);
int kw_posix_sem_post(kw_px_handle_t *s);
int kw_posix_sem_getvalue(kw_px_handle_t *s, int *value);
#endif
#if KW_CFG_POSIX_DIR  /* ---- dirent.h ---- */
/* Open a directory of the file system. Returns a handle (the number 1..KW_CFG_POSIX_DIRS as a pointer);
 * NULL with ENOENT, ENFILE (all directory objects in use), EIO. */
struct kw_px_dir *kw_posix_opendir(const char *path);
/* Next entry into *out ("." and ".." are left out). 1: filled; 0: no more; -1: EBADF, EIO, EFAULT. */
int kw_posix_readdir(struct kw_px_dir *dir, struct kw_dirent *out);
/* 0; EBADF. An open directory is closed (kw_fs_closedir()) by kw_posix_purge() too. */
int kw_posix_closedir(struct kw_px_dir *dir);
#endif
```

`include/kw/posix_proc.h` (firmware only, not exported; for `lib/posix`, `subsys/user` and `arch/`):

```c
#include "kw/posix.h"
#if KW_CFG_USERSPACE
#include "kw/kw_arch.h"  /* struct kw_arch_uregs */
#endif
struct kw_px_proc {  /* one per running program; 8 bytes without isolation, 44 with it */
    const void *base;  /* start of the program's block (kw_mod_base()); NULL: free */
#if KW_CFG_USERSPACE
    uintptr_t t_lo;  /* the program may read [t_lo, d_hi) and write [d_lo, d_hi) */
    uintptr_t d_lo, d_hi;
    struct kw_arch_uregs regs;  /* register values of its regions (3.7) */
    volatile uint8_t killed;  /* a thread of it faulted: its threads end (D29). kw_posix_proc_start() clears it */
#endif
    uint8_t threads_made;  /* 1 from the program's first pthread_create() on: its file slots stay with it (4.1; 13:25).
                            * Written by kw_posix_pthread_create() under kw_px_lock; kw_posix_proc_start() clears it */
};
extern struct kw_px_proc kw_px_procs[KW_CFG_POSIX_PROCS];
/* Store the errno that belongs to a KW_E* code (table 3.10) in the calling thread and return -1. Thread. */
int kw_px_fail(int kw_code);
/* Store a KW_PX_* number as the calling thread's errno and return -1. Thread. */
int kw_px_seterr(int posix_errno);
#if KW_CFG_USERSPACE
/* Abort every other thread of process slot that holds no kernel mutex: kw_thread_scan_range(.., 1) over
 * the program's block and over its pool threads; the caller is never aborted (4.2, D29). Thread. */
void kw_posix_proc_kill(uint32_t slot);
#endif
```

`lib/posix/kw_posix_int.h`: private to the component and the WHOLE interface between its source files. WP3 owns it. A hook is
defined by the package named at it and called only from `kw_posix_fd.c` and `kw_posix_proc.c`, which WP3 writes complete; with its
option off a hook is the inline form given, so no package edits another one's file.

```c
#include "kw/posix_proc.h"
extern kw_spinlock_t   kw_px_lock;  /* kw_posix_fd.c. Guards owner and busy of the file slots, the directory pool,
                                     * kw_px_procs[].base and the pools of 4.5 */
/* Close every file of process slot. all != 0: step 4 of 4.2, no thread of it is left; every slot is freed. all == 0:
 * kw_posix_exit() of the main thread, pool threads may still run (4.2; IP-10). Thread. */
void kw_px_close_all(uint32_t slot, uint32_t all);

#if KW_CFG_POSIX_FILES > 0
#include "kw/kw_fs.h"  /* kw_file_t */
struct kw_px_file {                 /* descriptor 3 + i is px_files[i]: no table besides the file objects (thin-layers) */
    kw_file_t f;                    /* its flag `open`, read under the file system's mutex, is the truth */
    uint8_t owner;                  /* process slot of the opener, 0 = firmware; KW_PX_FREE: free; kw_posix_init() writes that
                                     * into every slot (zeroed storage would mean "owned by the firmware"). Under kw_px_lock */
    uint8_t busy;                   /* 1 from open() to close(): the number is taken */
};
#define KW_PX_FREE 0xFFu
struct kw_px_file *kw_px_file_at(int fd);  /* the test of 4.1, two compares; NULL and EBADF. For kw_posix_tier2.c */
/* kw_posix_file.c (WP4). Results are KW_* codes; thread context */
int kw_px_file_open(struct kw_px_file *e, const char *path, int flags);
int kw_px_file_close(struct kw_px_file *e);  /* kw_fs_close() */
int kw_px_file_rw(struct kw_px_file *e, void *buf, uint32_t len, uint32_t wr);  /* count or code */
int kw_px_file_seek(struct kw_px_file *e, kw_off_t off, int whence);  /* new position or code */
int kw_px_file_sync(struct kw_px_file *e);
int kw_px_file_size(struct kw_px_file *e);
#endif  /* 0 files: every number from 3 on is EBADF, open() is ENOENT */
#if KW_CFG_POSIX_THREADS  /* kw_posix_thread.c (WP5) */
/* Step 1 of 4.2 for the pool threads of slot; returns those still alive. kill_only != 0: abort only,
 * free nothing, skip the caller (kw_posix_proc_kill()). */
uint32_t kw_px_thread_purge(uint32_t slot, uint32_t kill_only);
void kw_px_sync_free(uint32_t slot);  /* step 4: mutexes, conditions, semaphores of the slot */
#else  /* inline: 0; nothing */
#endif
#if KW_CFG_POSIX_DIR  /* kw_posix_dir.c (WP5) */
void kw_px_dir_free(uint32_t slot);  /* step 4: kw_fs_closedir() on every open directory of the slot */
#else  /* inline: nothing */
#endif
#if KW_CFG_USERSPACE  /* gate stubs (generated) that the ufn entries of kw_posix_stdio.c and kw_posix_thread.c use */
kw_ssize_t kw_gate_write(int fd, const void *buf, size_t len);
kw_ssize_t kw_gate_read(int fd, void *buf, size_t len);
int *kw_gate___errno(void);
void kw_gate_pthread_exit(void *ret);
#endif
```

### 3.3 The standard headers of the SDK (`lib/posix/include/`, `lib/libc/include/`)

Every header starts with `#include "kw/posix_abi.h"`, includes its siblings with quotes (`"sys/types.h"`), has include guards and nothing but
what is listed. A function is the alias of the `kw_posix_` function of 3.2 with the same name and the same comment (first line of each header:
`/* Reference: kw/posix.h */`). A function without such a twin carries its reference text in the SDK header itself: the table at the end of this section.

| Header | Content |
|---|---|
| `sys/types.h` | `typedef kw_ssize_t ssize_t;` and likewise `off_t time_t clockid_t useconds_t mode_t pid_t`; `size_t` from `stddef.h` |
| `errno.h` | `int *__errno(void);` `#define errno (*__errno())`; `#define EPERM KW_PX_EPERM` .. for the 39 names of 3.1, `#define EWOULDBLOCK EAGAIN` |
| `fcntl.h` | `O_RDONLY O_WRONLY O_RDWR O_ACCMODE O_APPEND O_CREAT O_TRUNC O_EXCL` from `KW_`; `int open(const char *path, int flags, ...);` (thin-layers: no `O_NONBLOCK`, no `fcntl()`) |
| `unistd.h` | `STDIN_FILENO 0`, `STDOUT_FILENO 1`, `STDERR_FILENO 2`, `SEEK_SET SEEK_CUR SEEK_END`; `int close(int); ssize_t read(int, void *, size_t); ssize_t write(int, const void *, size_t); off_t lseek(int, off_t, int); int fsync(int); int isatty(int); int unlink(const char *); int rmdir(const char *); unsigned sleep(unsigned); int usleep(useconds_t); pid_t getpid(void); void _exit(int) __attribute__((noreturn));` |
| `sys/stat.h` | `S_IFMT S_IFCHR S_IFDIR S_IFREG`, `S_ISREG(m) S_ISDIR(m) S_ISCHR(m)`; `struct stat` is `struct kw_stat` of 3.1; `int stat(const char *, struct stat *); int fstat(int, struct stat *); int mkdir(const char *, mode_t);` |
| `time.h` | `CLOCK_REALTIME CLOCK_MONOTONIC`; `struct timespec`; `int clock_gettime(clockid_t, struct timespec *); int nanosleep(const struct timespec *, struct timespec *);` |
| `stdio.h` | below |
| `string.h` (libc) | `memcpy memmove memset memcmp memchr strlen strcmp strncmp strcpy strncpy strchr strrchr strnlen strspn strcspn` with the C prototypes |
| `stdlib.h` (libc) | `EXIT_SUCCESS 0`, `EXIT_FAILURE 1`, `NULL`; `void exit(int) __attribute__((noreturn)); void abort(void) __attribute__((noreturn)); int atoi(const char *); long strtol(const char *, char **, int); unsigned long strtoul(const char *, char **, int); void *malloc(size_t); void free(void *); void *calloc(size_t, size_t); void *realloc(void *, size_t);` (the last four are defined by `kw/heap_impl.h` in the program) |
| `ctype.h` | `static inline` `isdigit isalpha isalnum isspace isupper islower isxdigit isprint toupper tolower` as range comparisons on ASCII; no table |
| `assert.h` | `#define assert(e) ((e) ? (void)0 : (dprintf(2, "assert %s:%d\n", __FILE__, __LINE__), abort()))`; empty with `NDEBUG` |
| `sched.h` | `int sched_yield(void);` |
| `pthread.h` | `typedef kw_px_handle_t pthread_t, pthread_mutex_t, pthread_cond_t; typedef struct kw_pthread_attr pthread_attr_t;` `pthread_mutexattr_t`, `pthread_condattr_t` (`uint32_t`, unused); `PTHREAD_MUTEX_INITIALIZER`, `PTHREAD_COND_INITIALIZER` = `KW_PX_STATIC_INIT`; `PTHREAD_CREATE_*`; the 17 `pthread_*` prototypes of 3.2; `static inline` `pthread_attr_init` (zero, initialised, joinable), `_destroy`, `pthread_attr_setstack(a, addr, size)`, `pthread_attr_setdetachstate(a, s)`, `pthread_equal`: they store fields and return 0 |
| `semaphore.h` | `typedef kw_px_handle_t sem_t;` the 7 `sem_*` prototypes |
| `dirent.h` | `typedef struct kw_px_dir DIR;` (declared in `kw/posix_abi.h`, never defined); `struct dirent` (72 B); `DT_DIR DT_REG`; `DIR *opendir(const char *); int closedir(DIR *); int kw_readdir(DIR *, struct dirent *);` and an inline `readdir(d)` that calls `kw_readdir(d, &e)` with a `static struct dirent e` of the program (so it works unprivileged) |
| `kw/heap_impl.h` (in `include/kw/`, D3) | 4.12 |

`stdio.h` (complete):

```c
typedef struct kw_px_stream FILE;  /* never defined: a FILE * is a descriptor + 1 */
#define stdin   ((FILE *)1)
#define stdout  ((FILE *)2)
#define stderr  ((FILE *)3)
#define EOF     (-1)
#define fileno(f)       ((int)(intptr_t)(f) - 1)
/* printf vprintf dprintf vdprintf snprintf vsnprintf puts putchar getchar perror: the prototypes of 3.2 under these names */
#define sprintf(buf, ...)       snprintf(buf, 0x7FFFFFFF, __VA_ARGS__)
#define fprintf(f, ...)         dprintf(fileno(f), __VA_ARGS__)
#define vfprintf(f, fmt, ap)    vdprintf(fileno(f), fmt, ap)
#define fputs(s, f)             dprintf(fileno(f), "%s", s)
static inline int fflush(FILE *f) { (void)f; return 0; }  /* nothing is buffered. A function, not the macro (0):
                                                             * the plain statement fflush(stdout); must compile with -Werror */
/* Streams over descriptors, compiled into the program that uses them (0 bytes in the firmware).
 * mode: "r" "w" "a" with an optional "+"; "b" is ignored. No ungetc, feof, ferror: test results. */
/* fopen(path, mode): open() with O_RDONLY for "r", O_WRONLY | O_CREAT | O_TRUNC for "w", O_WRONLY | O_CREAT | O_APPEND for
 * "a"; a '+' as second or third character makes it O_RDWR. Returns (FILE *)(intptr_t)(fd + 1), or NULL. */
/* fclose fread fwrite fputc fgetc fgets fseek ftell: static inline in the same way, one or two lines each.
 * fread(p, size, n, f) = 0 if size or n is 0, else read(fileno(f), p, size * n) / size (0 on error); fwrite
 * alike; fgets reads byte
 * by byte up to and including '\n' (NULL at the end with nothing read); fseek = lseek() < 0 ? -1 : 0;
 * ftell = lseek(fileno(f), 0, SEEK_CUR). */
```

Reference text of the functions that exist only in SDK headers or in `lib/libc` (no `kw_posix_` twin), as it stands at each of them:

| Function | Text |
|---|---|
| `strtol(s, end, base)`, `strtoul` | Skips blanks, an optional sign, and `0x` / `0` when base is 0 or 16; base 0 or 2..36. `*end` (if not NULL) = the first character not used, `s` if there was no digit. On overflow the result is `LONG_MAX`, `LONG_MIN` or `ULONG_MAX`; errno is NOT set (the functions are pure, D24, and cannot reach the thread's errno). Any context |
| `atoi(s)` | `(int)strtol(s, NULL, 10)` |
| `strrchr(s, c)`, `strnlen(s, max)` | as in C. Any context |
| `malloc(n)` | an 8-byte aligned block of the program's heap (4.12); NULL and `ENOMEM` if none fits; `malloc(0)` returns a block |
| `free(p)` | NULL is ignored; any other value must come from `malloc calloc realloc` and be freed once |
| `calloc(n, size)` | zeroed; NULL if `n x size` overflows or nothing fits |
| `realloc(p, n)` | `p == NULL`: `malloc(n)`. Else a new block with the first `min(n, old size)` bytes, and the old one is freed. NULL: nothing fits, `p` is still valid and unchanged |
| `fopen(path, mode)` | `open()` with the flags of the mode (above); NULL with the errno of `open()` |
| `fclose(f)` | `close()`; 0 or `EOF` |
| `fread(p, size, n, f)`, `fwrite` | the number of whole items; 0 if `size` or `n` is 0, at the end, or on error (errno tells) |
| `fgetc(f)`, `fputc(c, f)` | one byte; `EOF` at the end or on error |
| `fgets(buf, n, f)` | up to `n - 1` bytes, stops behind `'\n'`; NULL at the end with nothing read. From `stdin` on a terminal the Enter key arrives as `'\n'` (D10) |
| `fseek(f, off, whence)`, `ftell(f)` | `lseek()`; 0 / the position, or -1 |
| `pthread_attr_init(a)` | zero, initialised, joinable; 0 |
| `pthread_attr_setstack(a, addr, size)` | stores both and returns 0; `pthread_create()` checks them |
| `pthread_attr_setdetachstate(a, s)` | 0; `EINVAL` unless `s` is one of the two `PTHREAD_CREATE_*` |
| `pthread_attr_destroy(a)`, `pthread_equal(a, b)` | 0; `a == b` |
| `isdigit(c)` .. `tolower(c)` | ASCII only; `c` is an `unsigned char` value or `EOF`; no locale |

### 3.4 `include/kw/fmt.h`

```c
#include <stdarg.h>
#include <stdint.h>
struct kw_fmt_out {                             /* (thin-layers) */
    char    *buf;                               /* characters go to buf[len++] */
    uint16_t len, cap;                          /* snprintf() with a size above 65,535 sets cap to 65,535: the rest is counted, not stored */
    int    (*flush)(struct kw_fmt_out *o);      /* called when buf is full and once at the end; empties it. NULL: characters
                                                 * beyond cap are counted and not stored (snprintf) */
    void    *ctx;
};
/* Format fmt into o. Returns how many characters that were.
 * Conversions: %d %i %u %x %X %c %s %p %%. Flags: '-' (left), '0' (zero fill; with %d the sign comes
 * first). Width and, for %s, .precision (most characters taken): digits or '*' (an int argument).
 * Lengths l, z, h, hh are accepted and mean int (32 bits); ll means 64 bits only with KW_CFG_FMT_LL.
 * %p prints 8 hexadecimal digits; a NULL string prints "(null)". No floating point. At a conversion
 * it does not know, the rest of fmt is copied as it is and no further argument is read.
 * Stack: about 128 bytes (measured with the former form [P]) plus flush(). Any context in which flush() may be called and
 * that has this much stack. */
int kw_vfmt(struct kw_fmt_out *o, const char *fmt, va_list ap);
```

### 3.5 Export lines (thin-layers: they replace the manifests and `KW_POSIX_EXPORTS`; format: MS 3.5)

```c
/* lib/posix/kw_posix_fd.c */
KW_EXPORT_HEADER(posix, "unistd.h");            /* likewise fcntl.h sys/stat.h stdio.h time.h errno.h stdlib.h ctype.h assert.h kw/posix.h */
KW_EXPORT_RULE(posix, "const KW_O_RDONLY KW_O_WRONLY KW_O_RDWR");
                                                /* ... and every other KW_O_, KW_SEEK_, KW_CLOCK_, KW_S_IF, KW_PX_E name of kw/posix_abi.h */
kw_ssize_t kw_posix_write(int fd, const void *buf, size_t len) { ... }
KW_EXPORT_AS(posix, write, kw_posix_write);     /* the same address under the standard name: 8 B, 0 cycles */
/* elsewhere */
KW_EXPORT_AS(posix, __errno, kw_posix_errno);
KW_EXPORT_AS(posix, _exit, kw_posix_exit);
KW_EXPORT_ATTR(posix, vprintf, kw_posix_vprintf, "nodecl");
```

One line `KW_EXPORT_AS(posix, NAME, kw_posix_NAME)` behind each function, inside the `#if` of its option, all in the ONE group `posix`: `open close read write lseek printf dprintf snprintf puts putchar getchar
clock_gettime nanosleep usleep sleep exit abort getpid`; with `nodecl` (MS's rule for functions with a `va_list`) `vprintf vdprintf vsnprintf`; with files `unlink stat`; tier 2 `perror fsync fstat isatty`, with files
`mkdir rmdir rename`; threads: headers `pthread.h semaphore.h sched.h`, `const KW_PX_STATIC_INIT`, the 24 names of 3.2; directories: header `dirent.h`, `opendir`, `kw_readdir` = `kw_posix_readdir`, `closedir`.
Group `libc` (`lib/libc/*.c`): `memchr strcpy strncpy strchr` and, with tier 2, `strrchr strnlen strtol strtoul atoi`. `exit` in an image without this layer is the line `KW_EXPORT_AS(module, exit, kw_mod_exit)` of the loader (MS 3.6).
A derived board that switches an option off compiles neither the function nor its line; no file is edited for it.

The three directory calls need no `nodecl`: `DIR` is `struct kw_px_dir` on both sides, so the generated assertion compares real
prototypes (the first version used `uintptr_t` in `kw/posix.h`, and the assertion for `closedir` failed) and `kwgate.py` sees the types.

### 3.6 Kernel and loader hooks of the POSIX layer (CR-AL-1, CR-MS-1)

```c
/* include/kw/kw.h, at the end of struct kw_thread: 8 bytes per thread, 12 with isolation (13:25) */
#if KW_CFG_POSIX
    uint8_t  px_proc;  /* process slot 1..KW_CFG_POSIX_PROCS, 0 = none. 0 after kw_thread_create(); set by the
                             * thread itself: kw_posix_proc_enter(), or the entry function of a pthread */
    uint8_t  px_flags;  /* KW_PXT_*; 0 after kw_thread_create() */
    int      px_errno;  /* errno of the thread; 0 after kw_thread_create() */
#if KW_CFG_USERSPACE
    uintptr_t px_uerr;  /* KW_PXT_USER: address of the thread's errno in the program's memory, px_errno is then unused;
                             * else 0. 0 after kw_thread_create() (13:25) */
#endif
#endif
#define KW_PXT_USER  0x01u  /* thread of an isolated program: it has a kernel stack with struct kw_arch_uthread above */
#define KW_PXT_UMODE 0x02u  /* it runs, or will resume, unprivileged */
#define KW_PXT_POOL  0x04u  /* made by pthread_create(): its object lies in the thread pool */
#define KW_PXT_FAULT 0x08u  /* it faulted in user mode and is on its way out through kw_user_kill_self() (D29) */

/* kernel/kw_kernel.c, kw_thread_create(), with the other fields */
#if KW_CFG_POSIX
    t->px_proc = 0;
    t->px_flags = 0;
    t->px_errno = 0;
#if KW_CFG_USERSPACE
    t->px_uerr = 0;
#endif
#endif

/* subsys/module/kw_module.c, both under #if KW_CFG_POSIX && !KW_CFG_USERSPACE (IP-12: the main thread of an isolated
 * program starts in ux_entry(), app_entry() is then not compiled, and kw_user_start() reserves the slot: 4.9, 4.10):
 *   app_entry(): first statement kw_posix_proc_enter(m); the result of main() goes to kw_posix_exit() instead of
 *                kw_mod_exit().
 *   start(), program branch, before kw_thread_create(): r = kw_posix_proc_start(m); if (r < 0) return r;
 *                (a slot whose thread could not be created is freed by kw_posix_purge(), which the failure path runs) */
```

### 3.7 Isolation: `include/kw/user.h` (whole file inside `#if KW_CFG_USERSPACE`)

```c
#include <stdint.h>
#include <stddef.h>
#include "kw/kw.h"  /* kw_thread_t, kw_fault_info_t */
#include "kw/kw_module.h"  /* kw_mod_header_t */
#include "kw/posix_proc.h"  /* struct kw_px_proc; through kw/kw_arch.h the two structures of the architecture */

/* ---- gates: generated by scripts/kwgate.py into kw_gates.c ---- */
typedef intptr_t (*kw_gate_fn)(uintptr_t a0, uintptr_t a1, uintptr_t a2, uintptr_t a3);
struct kw_gate {  /* 8 bytes */
    kw_gate_fn fn;  /* the service: an ordinary kw_posix_* function */
    uint8_t    spec[4];  /* per argument: KW_GA_* << 5 | parameter (0..31) */
};
struct kw_gate_key {  /* 8 bytes; table sorted by key */
    uint32_t  key;  /* export key, bit 0 set */
    uintptr_t addr;  /* gate: its stub. pure: the function. ufn: its unprivileged entry */
};
#define KW_GA_VAL   0u  /* a number, or a pointer the service checks itself or never follows */
#define KW_GA_STR   1u  /* const char *: copied into the kernel stack (at most two per call) */
#define KW_GA_IN    2u  /* pointer to parameter x 4 bytes the service reads: copied (at most one per call, <= 32 bytes) */
#define KW_GA_INOPT 3u  /* the same; NULL is passed on */
#define KW_GA_OUT   4u  /* pointer to parameter x 4 bytes the service writes; a multiple of 4 */
#define KW_GA_RBUF  5u  /* pointer to bytes the service reads; their number is argument `parameter` (0: no check) */
#define KW_GA_WBUF  6u  /* pointer to bytes the service writes; their number is argument `parameter` */
#define KW_GA_DEV   7u  /* const struct kw_device *: an entry of kw_devices[] whose kw_dev_class[] is `parameter` (0: any class),
                         * and no device that waits, or waited, for a loadable driver (kw_unbound[]) (IP-2) */
extern const struct kw_gate kw_gates[];
extern const uint8_t kw_ngates;  /* at most 254 */
/* Gate numbers are sorted by failure style. What the dispatcher answers when IT finds the error:
 * n < [0]: -1 and errno; n < [1]: the error number, errno untouched (pthread_*); n < [2]: 0 / NULL and errno (opendir);
 * else KW_EINVAL, errno untouched (native functions; IP-2). */
extern const uint8_t kw_gate_style[3];
extern const char kw_gate_stubs[];  /* Arm: the stubs, 4 bytes each, in number order: gate n is kw_gate_stubs + 4 * n */
extern const struct kw_gate_key kw_gate_keys[];
extern const uint16_t kw_ngate_keys;
#define KW_SVC_SYSRET 255u  /* Arm: SVC number of the return from a system call (privileged code only) */
#define KW_SVC_ENTER  254u  /* Arm: first entry of a new user thread (privileged code only) */

/* Value for an import slot of a program: stub, pure function or ufn entry; 0: this export is denied
 * to isolated programs. key has bit 0 set. Any context. */
uint32_t kw_syscall_gate_find(uint32_t key);

/* ---- checks ---- */
/* 1 if the program may read (wr == 0) or write (wr != 0) the n bytes at a. With n == 0, a must still
 * lie in the program. Cannot wrap. Any context. */
int kw_user_ok(const struct kw_px_proc *p, uintptr_t a, uint32_t n, uint32_t wr);
/* Copy the string at s into buf[max], NUL included. Its length, or -KW_PX_EFAULT (it leaves the
 * program's memory), or -KW_PX_ENAMETOOLONG (no NUL within max bytes). Any context. */
int kw_user_str(const struct kw_px_proc *p, uintptr_t s, char *buf, uint32_t max);
/* Body of every system call: privileged, in the calling thread, on its kernel stack. n = gate number,
 * uf = the four argument words as the program left them. Returns the result for the program. */
intptr_t kw_user_dispatch(uint32_t n, const volatile uintptr_t *uf);
/* The three services that check a pointer themselves (gates nanosleep, pthread_create, pthread_join):
 * the twin of 3.2 once rem / fn and the stack in attr / ret passed kw_user_ok() and the alignment
 * test; else EFAULT (pthread_create: EINVAL for the stack) in the form of the twin. Thread. */
int kw_user_nanosleep(const struct kw_timespec *req, struct kw_timespec *rem);
int kw_user_pthread_create(kw_px_handle_t *th, const struct kw_pthread_attr *attr, void *(*fn)(void *), void *arg);
int kw_user_pthread_join(kw_px_handle_t th, void **ret);
/* Unprivileged entries (class ufn) of the stdio calls, defined in kw_posix_stdio.c: kw_user_printf,
 * kw_user_vprintf, kw_user_dprintf, kw_user_vdprintf, kw_user_puts, kw_user_putchar, kw_user_getchar,
 * kw_user_perror. Prototype, result and reference text of the twin kw_posix_<name>() in 3.2; the same
 * code, its I/O through gate stubs. They run with the program's rights and use no firmware variable. */

/* ---- loader side (CR-MS-2) ---- */
struct kw_uhead {  /* kernel part of a program's block, right behind its kw_thread_t; followed by the
                                     * kernel stack (KW_CFG_USER_KSTACK_SIZE bytes) and struct kw_arch_uthread */
    uint8_t  *image;  /* address of image word 0 */
    uintptr_t t_lo, d_lo, d_hi;  /* text region [t_lo, d_lo), data region [d_lo, d_hi) */
    uintptr_t ustack_lo, ustack_hi; /* stack of the main thread; its lowest 32 bytes are the guard */
};
#define KW_USER_HEAD ((uint32_t)(sizeof(struct kw_uhead) + KW_CFG_USER_KSTACK_SIZE + sizeof(struct kw_arch_uthread)))
/* Bytes the block needs behind its kernel part (padding, image, .bss, stack). KW_OK; KW_ENOEXEC: the
 * text part is no multiple of the image's alignment (CR-MS-4). Any context. */
int kw_user_block_bytes(const kw_mod_header_t *h, uint32_t *bytes);
/* Fill uh for a block whose kernel part ends at kend (a multiple of 8). Any context. */
void kw_user_place(struct kw_uhead *uh, uintptr_t kend, const kw_mod_header_t *h);
/* Start the program whose block starts at base (the value kw_posix_purge() later gets as lo): process
 * slot and regions, the arguments at the top of the user stack (argv[0] = a copy of name), main thread
 * t on the kernel stack behind uh, first return unprivileged into main_fn(argc, argv). KW_OK;
 * KW_ENOMEM no process slot; KW_EINVAL the arguments do not fit; else the result of
 * kw_thread_create(). Thread. */
int kw_user_start(const void *base, kw_thread_t *t, struct kw_uhead *uh, const char *name,
                  uintptr_t main_fn, uint8_t prio, int argc, char *const argv[]);
/* Create a thread of the isolated program in process slot `slot` on the kernel stack kstack, which
 * has struct kw_arch_uthread right above its KW_CFG_USER_KSTACK_SIZE bytes. is_main != 0: the
 * program's main thread; 0: a pool thread (KW_PXT_POOL). It first runs pc(a0, a1) unprivileged on
 * [ulo, uhi) (uhi is rounded down to 8): guard at ulo, its errno in the 4 bytes below uhi; when pc
 * returns it enters the stub ret. Result of kw_thread_create(). Thread. */
int kw_user_thread_create(kw_thread_t *t, void *kstack, const char *name, uintptr_t pc, uintptr_t a0,
                          uintptr_t a1, uintptr_t ulo, uintptr_t uhi, uint8_t prio, uintptr_t ret,
                          uint32_t slot, uint32_t is_main);
/* No thread of p is left: no core keeps its regions (cross-core call). Thread. */
void kw_user_proc_end(struct kw_px_proc *p);
/* For the architecture's fault code, for a fault taken from unprivileged thread mode: marks the
 * process of t killed and calls kw_user_fault_hook(). The caller then lets t continue, privileged on
 * its kernel stack, in kw_user_kill_self(). Fault handler. */
void kw_user_fault(kw_thread_t *t, const kw_fault_info_t *info);
/* Weak, default empty: report the fault of a program. slot = its process number. info holds pc, lr and
 * the registers of the program whenever its stacked frame was readable (CR-AL-3). Fault handler. */
void kw_user_fault_hook(const kw_fault_info_t *info, uint32_t slot);
/* End the caller's program (D29): mark it killed, kw_posix_proc_kill(), kw_thread_exit(). Thread,
 * privileged, no kernel mutex held. No return. */
void kw_user_kill_self(void) __attribute__((noreturn));
#define kw_user_die() kw_user_kill_self()  /* bad gate number */
```

Architecture side, declared in `kw/kw_arch.h` under the option; the two structures in `kw_arch_cpu.h` of every architecture, `arch/sim`
included. Each `struct kw_arch_uthread` begins with the same members `uerr`, `proc`, `is_main`, which `kw_user.c` uses:

```c
/* Arm */
struct kw_arm_region { uint32_t rbar, rasr; };  /* rbar carries VALID and the region number */
struct kw_arch_uregs { struct kw_arm_region r[3]; };  /* regions 3, 4, 5 of a program; rasr 0 = unused */
struct kw_arch_uthread {  /* 24 bytes; 88 with KW_CFG_FPU. Right above a user thread's kernel stack */
    int      *uerr;  /* common: where the thread's errno lies in the program; ux_entry() copies it to px_uerr */
    uint8_t   proc;  /* common: its process slot */
    uint8_t   is_main;  /* common: 1 = the program's main thread, 0 = a pool thread */
    uint8_t   pad[2];
    uint32_t *uframe;  /* user stack pointer at the system call in progress */
    struct kw_arm_region guard;  /* region 6: 32 bytes without access at the base of its user stack */
    uint32_t  uexc;  /* EXC_RETURN of that system call (FPU: whether the user frame is the long one) */
#if KW_CFG_FPU
    uint32_t  fp[16];  /* s16-s31 of the program during a system call */
#endif
};
#define KW_ARCH_USER_RED 32u  /* bytes a handler may write below a user stack pointer; 100 with KW_CFG_FPU
                               * (r4-r11, EXC_RETURN, s16-s31: AL's PendSV) */
/* RISC-V:     struct kw_arch_uregs { uint32_t pmpaddr[3]; };
 *             struct kw_arch_uthread { <the common 8 bytes>; uintptr_t hart, utp, ugp; uint32_t pad2; };  (4.11)
 *             KW_ARCH_USER_RED 0 (a trap from user mode saves on the kernel stack)
 * Simulation: struct kw_arch_uregs { uint32_t unused; };
 *             struct kw_arch_uthread { <the common bytes>; uintptr_t pc, a0, a1, ret; };  KW_ARCH_USER_RED 0;
 *             kw_arch_user_enter() calls pc(a0, a1) and hands the result to ret */
/* Valid once kw_thread_create() has run for t (it sets stack_base and stack_size): never before. */
#define KW_UTHREAD(t) ((struct kw_arch_uthread *)(void *)((uint8_t *)(t)->stack_base + (t)->stack_size))

/* Grid in bytes: the region boundaries of a program with `text` bytes of code and `data` bytes behind
 * them are multiples of it. A power of two >= 32 (Arm), the PMP grain (RISC-V). Any context. */
uint32_t kw_arch_user_grid(uint32_t text, uint32_t data);
/* Fill p->regs from p->t_lo, p->d_lo, p->d_hi (all on the grid). Thread. */
void kw_arch_user_regions(struct kw_px_proc *p);
/* Prepare u for a thread that does not exist yet; the thread object is not used, because
 * kw_thread_create() has not run. The caller has set the common members except uerr. Sets the guard
 * values for [ulo, ulo + 32), u->uerr = uhi - 4 (that word becomes 0) and the frame from which the
 * first return to user mode starts pc(a0, a1) with the return address ret and the stack top uhi - 8.
 * uhi is a multiple of 8. Thread. */
void kw_arch_user_thread_init(struct kw_arch_uthread *u, uintptr_t ulo, uintptr_t uhi, uintptr_t pc,
                              uintptr_t a0, uintptr_t a1, uintptr_t ret);
/* The calling thread, privileged on its kernel stack, becomes unprivileged at the frame prepared by
 * kw_arch_user_thread_init(). No return. Arm: a label in kw_arm_user_asm.S. */
void kw_arch_user_enter(void) __attribute__((noreturn));
/* Every core, before its first thread runs and after the architecture's own MPU set-up: static
 * regions, protection on; kw_fatal_hook(5) if the core lacks what is needed. */
void kw_arch_user_core_init(void);
/* First address at which the module arena may start so that nothing of it lies inside the static
 * regions of the firmware image; free_start = __kw_code_free_start (CR-MS-6). Arm: less than 1/64 of
 * the region size above free_start (4.9); RISC-V: free_start rounded up to the grain; simulation:
 * free_start. Any context. */
uintptr_t kw_arch_user_arena_start(uintptr_t free_start);
/* On the calling core: drop the regions if they are those of proc. Runs through kw_smp_call(). */
void kw_arch_user_forget(void *proc);
#define KW_ARCH_SWITCH_HOOK(next) kw_arm_user_switch(next)  /* Arm (CR-AL-2); RISC-V: kw_rv_user_switch */
```

SoC properties (`soc/<soc>/kw_soc.h`, inherited by derivatives; FRAME 8a rule 4):

| Macro | Meaning | Default of `kw_arch_cpu.h` |
|---|---|---|
| `KW_SOC_HAS_MPU` (exists, FD 7; tested with `defined()`, never by value) | the cores have an MPU / at least 5 PMP entries and unprivileged mode | not defined; a derivative of such a SoC that lacks the MPU says `#undef KW_SOC_HAS_MPU` |
| `KW_SOC_MPU_RAM_ATTR` | `MPU_RASR` bits TEX, S, C, B for code RAM and the module arena | `0x00020000u` (C = 1: normal memory, write-through) [M] |
| `KW_SOC_PMP_ENTRIES`, `KW_SOC_PMP_GRAIN` | RISC-V: implemented entries; smallest region in bytes | 16, 4 [A] |

### 3.8 Gate descriptions (`*.gates`) and `scripts/kwgate.py`

A `*.gates` file stands beside the sources of its component. **With `KW_CFG_USERSPACE=1` every exported name of the image stands in exactly one `*.gates` file** (13:25): with its gate (class `gate`, `pure` or
`ufn`), or as a line `deny NAME`; a name in none, or in two, is a build error of `kwgate.py`, so a forgotten file or a new export is noticed at once. An isolated program that imports a denied name is refused with `KW_ENOSYM`; the same file loads
unisolated. A class function changes from `deny` to a gate when its area writes the gate line (`dev:CLASS`, buffers by their length; IP-2). The tables hold only the names that the export table of the image holds (IP-5); the rule about the lines is checked against every name of `exports.json`. A line for a name that this image does not export is skipped. The compiler's
helpers have their `pure` lines in `lib/libgcc_armv6m.gates`, `libgcc64.gates`, `libgcc64s.gates`. `kwgate.py gen` reads every `*.gates` file of the components of the image.

```text
# lib/posix/posix.gates     NAME  CLASS  [TARGET  SPEC per parameter of NAME]      or:  deny NAME...
# CLASS of a gate says what the dispatcher answers for a bad argument:  gate = -1 and errno;
# gate:num = the error number (pthread_*);  gate:null = 0 and errno (opendir);  gate:kw = KW_EINVAL (native functions)
# +NAME...  at the end of a line: gates that TARGET itself enters.  keep NAME...: gates that the start code enters (IP-5)
keep exit
open            gate  kw_posix_open            str val
close           gate  kw_posix_close           val
read            gate  kw_posix_read            val wbuf:2 val
write           gate  kw_posix_write           val rbuf:2 val
lseek           gate  kw_posix_lseek           val val val
__errno         gate  kw_posix_errno
clock_gettime   gate  kw_posix_clock_gettime   val out:4
nanosleep       gate  kw_user_nanosleep        in:4 ptr
usleep          gate  kw_posix_usleep          val
sleep           gate  kw_posix_sleep           val
exit            gate  kw_posix_exit            val
_exit           gate  kw_posix_exit            val
abort           gate  kw_posix_abort
getpid          gate  kw_posix_getpid
printf          ufn   kw_user_printf   +write
vprintf         ufn   kw_user_vprintf  +write
dprintf         ufn   kw_user_dprintf  +write
vdprintf        ufn   kw_user_vdprintf +write
puts            ufn   kw_user_puts     +write
putchar         ufn   kw_user_putchar  +write
getchar         ufn   kw_user_getchar  +read
snprintf        pure
vsnprintf       pure

# kernel/kernel.gates (beside kernel/*.c): several names in a line are allowed
deny kw_thread_create kw_thread_exit kw_sem_give kw_sem_take

# drivers/core/core.gates: the group device (IP-1, IP-2). The names of device_drv are denied there too
kw_dev_find_class  gate:null  kw_dev_find_class  str val
deny kw_dev_get_from kw_dev_put_from kw_dev_state kw_dev_is_ready kw_dev_error
# form of a class line, for the area of the class (nor-user.md owns the lines of flash):
#   kw_flash_read  gate:kw  kw_flash_read  dev:flash val wbuf:3 val
```

(nor-user) `drivers/flash/flash.gates` stands in `nor-user.md` section 8: thirteen gates and `deny kw_flash_seal kw_flash_driver_register`. Eleven of them enter a service `kw_user_flash_*` (`drivers/flash/flash_gate.c`), which applies the rule of the board (`kw,user-access`, `kw,user-range` of the node: what programs may do with
this chip) before it calls the class. A structure with an inner pointer (`struct kw_flash_cmd`) comes copied (`in:4`), and the service checks the inner pointer and length of the COPY with `kw_user_ok()`; `protect`, `protection` and `sreg` take `ptr`, because their argument is read and written, may be NULL, or is one byte.

`SPEC`: `val` (an integer), `ptr` (a pointer the service checks itself or only stores; same byte as `val`), `str`, `in:WORDS`,
`inopt:WORDS`, `out:WORDS` (the pointer must be a multiple of 4), `rbuf:ARG`, `wbuf:ARG` (thin-layers: no `ioc:ARG`), `dev:CLASS` (a class name of `classes.json`, or `any`; the only SPEC for a parameter of type `const struct kw_device *`: `ptr` would let
a program hand over a structure of its own, through whose table the class function would jump privileged; IP-2). The other files: `unlink ... str`;
`stat ... str out:22`; in `posix_tier2.gates` `fsync ... val`, `fstat ... val out:22`, `isatty ... val`,
`perror ufn kw_user_perror +write +__errno`; `mkdir ... str val`; `rmdir ... str`; `rename ... str str`; in `posix_threads.gates` every `pthread_*`
line has the class `gate:num`, every handle pointer is `out:1`, `abs` arguments are `in:4`, `pthread_create gate:num
kw_user_pthread_create out:1 inopt:8 ptr ptr +pthread_exit` (a NULL `attr` reaches the service, which answers `EINVAL` as without isolation),
`pthread_join gate:num kw_user_pthread_join val ptr`, `sem_getvalue ... out:1 out:1`; `opendir gate:null kw_posix_opendir str`;
`kw_readdir ... val out:18`; `closedir ... val`; every name of `libc*.gates` and of the three `libgcc*.gates` is `pure` (`strtol` and
`strtoul` too: they do not set errno, 3.3). `kw_user_nanosleep`, `kw_user_pthread_create`, `kw_user_pthread_join` are the three
services that check a pointer themselves (`rem`; `fn` and the stack in `attr`; `ret`), alignment included.

```
kwgate.py gen  --json exports.json --groups ALL[,g1]|g1,g2 [--for a.kwm,b.kwm] --keys exports.keys --abi exports.abi
               --classes classes.json --arch arm|riscv|host -o DIR FILE.gates...                       (IP-2, IP-5)
        --groups, --for: the choice of `kwmod.py table`, made by the SAME function of kwmod.py (imported): kw_gate_keys[] has exactly
        the names of kw_exports.c that have a gate, pure or ufn line; kw_gates[] and the stubs have the gates of these names, those that
        their lines name with +NAME, and the `keep` ones. So a function that no chosen name needs is not referenced.
        With keys of tagalg 0 (host compiler without digest) the checks that need a prototype are skipped, with one note; they run
        in every target build of the same files.
        writes DIR/kw_gates.c and DIR/kw_gate_stubs.S (host: kw_gate_stubs.c). Status 1 and "kwgate: <file>:<line>: <text>" for:
        more than 254 gates; an export of the image that no line names, or that two lines name, `deny` lines included
        (13:25); a gate whose prototype (tag of exports.abi) has
        more than four parameters, or a parameter or result of 64 bits or of a structure type; a number of SPECs other
        than the number of parameters; `val` on a pointer parameter; `ptr` or a checked kind on an integer; in / inopt
        above 8 words; two `in` or three `str` in one line; rbuf / wbuf whose ARG is not an integer parameter;
        `pure` or `ufn` on a data export; gate:num or gate:kw on a result that is not int, gate:null on one that is no pointer;
        a pointer to kw_device without `dev:`, `dev:` on anything else or with an unknown class; +NAME or keep of a name that has no
        gate line. Functions with `nodecl` (va_list) may only be `pure` or `ufn`.
```

Gate numbers are the positions in the list of gate NAMEs sorted by failure style (-1, number, null, kw) and then by name; they exist only inside one firmware image. Stub n lies at `kw_gate_stubs + 4 * n`: that is how the SVC handler finds n without reading anything the program could change (4.7). Generated files:

```c
/* kw_gates.c: generated; includes only kw/user.h and declares every target, stub, pure and ufn symbol as `void sym(void)`.
 * --arch host: the names of the C library (a fixed list in the tool: those of the group libc) come from <string.h> and
 * <stdlib.h> instead, because a hosted compiler refuses to redeclare its built-in functions (-Werror). */
const struct kw_gate kw_gates[] = {
    /*  5 read */ { (kw_gate_fn)kw_posix_read, { 0x00, 0xC2, 0x00, 0x00 } },  /* one line per gate, in number order */
};
const uint8_t kw_ngates = 16;
const uint8_t kw_gate_style[3] = { 16, 16, 16 };  /* tier 1: every gate has the style "-1 and errno" */
const struct kw_gate_key kw_gate_keys[] = {  /* ascending by key */
    { 0x0a3f19c5u, (uintptr_t)kw_gate_close },  /* close: gate 3 */
    { 0x1b77e2a1u, (uintptr_t)memcpy },  /* memcpy: pure */
    { 0x2c0d55f3u, (uintptr_t)kw_user_printf }, /* printf: ufn */
};
const uint16_t kw_ngate_keys = 46;
```

```asm
@ kw_gate_stubs.S, --arch arm: section .text.kw_gates, .balign 4, the global label kw_gate_stubs in front; per gate, in number order
    .global kw_gate_close
    .thumb_func
kw_gate_close:
    svc   #3
    bx    lr
@ --arch riscv (not assembled here), with .option norvc:   kw_gate_close: li t0, 3 ; ecall ; ret
@ --arch host: kw_gate_stubs.c instead, per gate
@     intptr_t kw_gate_close(uintptr_t a0, uintptr_t a1, uintptr_t a2, uintptr_t a3)
@     { uintptr_t uf[4] = { a0, a1, a2, a3 }; return kw_user_dispatch(3, uf); }
@ so that the ufn entries link on the host and a test of 6.2 calls a gate like a program does
```

`kw_gates.c` includes no header that declares the targets, so one symbol type serves all; it is compiled with the image's flags.

### 3.9 CMake

```cmake
# lib/posix/CMakeLists.txt
kw_component(posix
  SOURCES     kw_posix_fd.c kw_posix_stdio.c kw_posix_time.c kw_posix_proc.c
  SOURCES_IF  KW_CFG_POSIX_FILES   kw_posix_file.c
  SOURCES_IF  KW_CFG_POSIX_TIER2   kw_posix_tier2.c
  SOURCES_IF  KW_CFG_POSIX_THREADS kw_posix_thread.c
  SOURCES_IF  KW_CFG_POSIX_DIR     kw_posix_dir.c
  ENABLE      KW_CFG_POSIX)          # no KINDS argument exists: a component is in firmware and host sets unless TARGET_ONLY
kw_component(posix_headers              # the standard headers: never on the include path of a host set
  SOURCES     kw_posix_abi.c
  INCLUDES    include
  ENABLE      KW_CFG_POSIX
  TARGET_ONLY)
# subsys/user/CMakeLists.txt
kw_component(user SOURCES kw_user.c ENABLE KW_CFG_USERSPACE)
# arch_kernel of arch/arm and of arch/sim:  SOURCES_IF KW_CFG_USERSPACE kw_arm_user.c kw_arm_user_asm.S  /  kw_sim_user.c
# lib/utils/CMakeLists.txt:                kw_component(fmt SOURCES kw_fmt.c)

# cmake/kw_posix.cmake   (thin-layers: no KW_POSIX_EXPORTS; the group posix is in an image exactly when its code is)
# kw_user_gates(<image> <dir> "<groups>" "<module files>" <objects-var>)                                      (IP-5)
#   For an image with KW_CFG_USERSPACE=1; called by kw_image_exports() behind `kwmod.py table`, with the same groups and
#   module files (EXPORTS_FOR). Its command depends on <dir>/exports.json, <dir>/sdk/exports.keys, exports.abi, these module
#   files, classes.json, kwgate.py, kwmod.py and the .gates files; the modules are built from the keys alone, so there is no cycle.
#   Passes the .gates files of the components of the image, and those of `kw_add_image(... GATES <file>...)` for the image's own
#   exports (group app; property KW_SET_<image>_GATES), to kwgate.py gen; appends the objects of
#   <dir>/gen/kw_gates.c and <dir>/gen/kw_gate_stubs.S to <objects-var>.
```

A firmware image names the components `posix posix_headers fmt` (and `user`) and chooses the group `posix` like any other (`EXPORTS ALL`, or `posix` in its list, or `EXPORTS_FOR`; thin-layers); host test sets
name `posix fmt` (and `user`). Programs are built with `kw_add_module(<name> FIRMWARE <image> KIND app STACK <bytes> SOURCES ...)`, unchanged.

### 3.10 Result codes of drivers and file system -> `errno` (`kw_px_fail()`, 17-byte table)

| `KW_` | errno | | `KW_` | errno |
|---|---|---|---|---|
| `ETIMEOUT` | `ETIMEDOUT` 116 | | `ENOEXEC`, `EVERSION`, `ENOSYM` | `ENOEXEC` 8 |
| `EAGAIN` | `EAGAIN` 11 | | `ENOENT` | `ENOENT` 2 |
| `EINVAL` | `EINVAL` 22; `EINVAL` of `kw_fs_read()` / `_write()` (the file is not open any more) is `EBADF` 9 (IP-10) | | `ENOSPC` | `ENOSPC` 28 |
| `EISR`, `EPERM` | `EPERM` 1; `EPERM` of `kw_fs_read()` / `_write()` (wrong access mode) is `EBADF` 9 (thin-layers) | | `EIO`, any unknown code | `EIO` 5 |
| `ENOMEM` | `ENOMEM` 12 | | `ENODEV` | `ENODEV` 19 |
| `EBUSY` | `EBUSY` 16 | | `ENOTSUP` | `ENOTSUP` 134 |
| `EEXIST` | `EEXIST` 17 | | | |

Where `kw_fs` folds littlefs codes (BR 3.4) the detail is lost: not a directory or name too long is `EINVAL`, directory not empty `EBUSY`.

### 3.11 Devicetree

The area has no hardware and no binding of its own. It reads `KW_DT_CONSOLE` (`/chosen/stdout-path`) and `KW_DT_CODE_RAM_BASE / _SIZE` (thin-layers: no
`kw_devnames[]`, no `/dev` names; an alias is the name under which a module finds a device with `kw_dev_find()`). `chosen { stdout-path = &uart0; };` gives descriptors 0, 1, 2.

The tests of 6.1 need no device of their own any more (thin-layers): files lie on the RAM disk, the console is BC's `xuart_model`.

## 4. Algorithms

### 4.1 File slots and console (`kw_posix_fd.c`; thin-layers, it replaces the descriptor table)

```c
struct kw_px_file px_files[KW_CFG_POSIX_FILES];     /* 3.2; descriptor 3 + i is px_files[i] */
static const struct kw_device *px_con;              /* the console of 0, 1, 2; NULL: the null device */
kw_spinlock_t kw_px_lock;
```

**Every `read()`, `write()`, `lseek()` on a file:** `i = fd - 3`; `i >= KW_CFG_POSIX_FILES` or `px_files[i].owner != kw_thread_self()->px_proc`: `EBADF`; `len` 0: result 0; else `kw_fs_read(&px_files[i].f, buf, len)` (`len` cut to
0x7FFFFFFF) and the result or `kw_px_fail(r)`. Two compares, no lock, no count: 67 cycles of POSIX code in the model [T] against 263 with the table [M]. The one lock of the call is the file system's mutex. A wrong access mode is refused by littlefs (`KW_EPERM`, reported as `EBADF`).

**Needed from the file-system wrapper.** R-FS-2: it takes `fs->lock` itself instead of giving littlefs lock callbacks; `kw_file_t` gets `uint8_t open` (set by `kw_fs_open()`, cleared by `kw_fs_close()`, both under the mutex); `kw_fs_open()` stores `f->fs` before
it takes the mutex and nothing clears it afterwards; every file call answers `KW_EINVAL` for `f->fs == NULL` before the mutex and, under the mutex, for a file that is not open. R-FS-3: the list of open objects, `kw_fs_purge()`, `kw_fs_root()`, `kw_fs_set_root()`. Then:

- **`close()` while another thread is in `read()`:** the reader holds the mutex; `kw_fs_close()` waits for it and closes; a reader that comes later gets `EBADF`.
- **Several threads on one descriptor:** one after the other, position shared.
- **A number given out again while a thread is still inside:** only a process with several threads can do that to itself: a program that called `pthread_create()`, and process 0, which holds every firmware thread and every thread made with the native
  `kw_thread_create()`, also by a program (D7). Under `kw_px_lock`, `close()` sets `busy = 0`; `owner` becomes `KW_PX_FREE` only if the process is a program that never called `pthread_create()` (`threads_made` of its `struct kw_px_proc`, set by `kw_posix_pthread_create()`; 13:25). A slot of a program with threads
  stays with that program, which uses it again itself, until the program ends; a slot of process 0 stays with process 0 for good. So no thread can ever reach a file that ANOTHER process opened under the same number.
- **`kw_posix_open()`:** refuse an empty path (`ENOENT`), bits outside `KW_O_USER_MASK` and access mode 3 (`EINVAL`), no root file system (`fs = kw_fs_root()` is NULL: `ENOENT`). Under `kw_px_lock` the lowest slot that is free, or the caller's own and not busy: `owner = me, busy = 1`; none: `ENFILE` (13:25: one pool for the system). Then `kw_px_file_open()`:
  `kw_fs_open(fs, &e->f, path, lf)` with the flags translated to those of `kw_fs.h` (CR-FS-1): `KW_FS_O_RDONLY / _WRONLY / _RDWR` for access mode 0 / 1 / 2 (littlefs 1, 2, 3), `| KW_FS_O_CREAT` (0x0100), `| KW_FS_O_EXCL` (0x0200), `| KW_FS_O_TRUNC` (0x0400), `| KW_FS_O_APPEND` (0x0800); P8 pins the table. On failure
  the slot is given back as by `close()`. A thread killed between the two steps leaves a slot that the purge closes (`kw_fs_close()` answers `KW_EINVAL`: before the mutex for a slot that was never opened, under it for one that is not open); inside `kw_fs_open()` it holds the mutex and `kw_thread_scan_range()` does not abort it. No mutex lies on a stack any more.

| Call | File | 0, 1, 2 with a console | Null device |
|---|---|---|---|
| `read` | above | 1 and 2 as 0: `kw_serial_read(dev, buf, len, KW_FOREVER)`, every CR in the result becomes LF | 0 |
| `write` | above | the buffer is cut at every line feed: `kw_serial_write(dev, piece, n)`, then `kw_serial_write(dev, "\r\n", 2)`; `KW_ENODEV` (suspended or failed): result `len`; another error: -1 | `len` |
| `lseek` | `kw_fs_seek()` | `ESPIPE` | `ESPIPE` |
| `close` | above | 0 | 0 |
| `fsync` (tier 2) | `kw_fs_sync()` | `EINVAL` | `EINVAL` (13:25) |
| `fstat` (tier 2) | zeroed; `S_IFREG`; `kw_fs_size()` | zeroed; `S_IFCHR` | `S_IFCHR` |
| `isatty` (tier 2) | 0, `ENOTTY` | 1 | 0, `ENOTTY` |

`kw_posix_init()`: `KW_PX_FREE` into every `owner`; then the console: `px_con = KW_DT_CONSOLE` if the generated header defines it and the driver model is on, else NULL; the result is `KW_OK` (INT-07: no port is started).
`kw_posix_console(dev)`: `if (dev != NULL && !kw_dev_is_ready(dev)) return KW_ENODEV; px_con = dev; return KW_OK;`; `dev == NULL`: the null device.
`stat(path)`: `kw_fs_stat()`: `S_IFDIR` or `S_IFREG` and the size.

### 4.2 Purge and exit (`kw_posix_proc.c`)

All of this section except `kw_posix_exit()` is compiled only with `KW_CFG_MODULES`; without it `kw_posix_exit()` is
`kw_thread_exit()` and `getpid()` returns 0.

`kw_posix_purge(lo, hi)` (thin-layers), with `p` = the process whose `base == lo` and `slot` its number. None: return 0; that is the case of every
driver module, whose files belong to the firmware (D7, CR-SH16-1).

1. `busy = kw_px_thread_purge(slot, 0)` (`KW_CFG_POSIX_THREADS`): for every pool thread with `proc == slot`:
   `n = kw_thread_scan_range((uintptr_t)&px_thr[i], (uintptr_t)(&px_thr[i] + 1), 1)`. Its object does not lie in `[lo, hi)`, so it is
   scanned by its own range; that aborts it only while it holds no kernel mutex (AL 4.11). `n == 0`: dead and off its core, or never
   created (state "starting" of a creator that was aborted): `proc = 0` (free). `busy += n`.
2. `live = busy + kw_thread_scan_range(lo, hi, 0)`: threads of the program that still exist.
3. `live != 0`: close nothing; return `live` plus the number of slots with `owner == slot` and `busy` set. The unload loop aborts the threads; one that is inside a file call holds the file system's mutex, is not aborted there and finishes the call first.
4. `live == 0`: `kw_px_close_all(slot, 1)` calls `kw_fs_close()` on every slot with `owner == slot` and `busy` (`KW_EINVAL` of one that was never opened or is closed already is no error) and sets `owner = KW_PX_FREE, busy = 0` for every slot of the process;
   `kw_px_sync_free(slot)` frees the synchronisation objects, `kw_px_dir_free(slot)` calls
   `kw_fs_closedir()` on every directory object with `proc == slot` and frees it (freeing alone would leave it in littlefs' list),
   `kw_user_proc_end(p)` (isolation), `p->base = NULL`. Return 0.

Why an aborted thread cannot leave a half-opened or half-closed file: `kw_thread_scan_range()` aborts a thread wherever it was
preempted unless it holds a mutex. `kw_fs_open()` and `kw_fs_close()` change the object only under the file system's mutex, so a thread dies either before that span or after it, and the flag `open` of the
object says which. A thread that is stuck inside the span keeps the program `STUCK`, as one stuck in any driver call does.

`kw_px_close_all(slot, 0)` (IP-10), with pool threads that may still run: `kw_fs_close()` on every slot with `owner == slot` and `busy`. Its result decides under `kw_px_lock`: not `KW_EINVAL` (this call has closed the file): `busy = 0`, and `owner` as at `close()` (4.1: `KW_PX_FREE`
only if `threads_made` is 0). `KW_EINVAL`: the slot stays as it is: a pool thread is between taking the slot and `kw_fs_open()`, or has just closed the file itself; clearing `busy` there would give an object that is being opened to the next `open()`. The purge closes what is left.

`kw_posix_exit(code)`: in a program's main thread `kw_px_close_all(slot, 0)`, whether or not the program has pool threads (IP-10); then `kw_mod_exit(code)`, which ends the calling thread (in a pool or firmware thread that is all it does).
`kw_posix_proc_start()` answers `KW_EEXIST` if a slot has this `base` already (one compare in its loop: a loader that reserves twice is noticed at the first load; IP-12); else it takes the first slot with `base == NULL` under the lock and clears the rest of the record there, `threads_made` included: `killed` of
the program that had the slot before must not end the new one at its first system call. `kw_posix_proc_enter()` stores the slot in
`kw_thread_self()->px_proc`. `kw_posix_proc_kill(slot)` (isolation, D29): `kw_px_thread_purge(slot, 1)` (flag 1 on every pool
thread of the slot except the caller; nothing is freed), then `kw_thread_scan_range((uintptr_t)p->base, p->d_hi, 1)`.

### 4.3 Formatter and stdio

`kw_vfmt()` is the shell's loop with `va_list`, a buffer (`struct kw_fmt_out`, 3.4; thin-layers) instead of a call per character, the sign emitted before zero padding, `%i %X`,
`*`, `.precision` for `%s`, and the rule for unknown conversions; numbers are built backwards in a 12-byte buffer (22 with
`KW_CFG_FMT_LL`). The shell keeps `out()` (LF -> CR LF) behind its `flush`.

```c
typedef kw_ssize_t (*px_wr_t)(int fd, const void *buf, size_t len);
struct px_out { struct kw_fmt_out o; px_wr_t wr; int fd; int err; char buf[32]; };
static int px_flush(struct kw_fmt_out *o)
{
    struct px_out *p = o->ctx;
    if (o->len != 0 && p->err == 0 && p->wr(p->fd, o->buf, o->len) < 0)
        p->err = -1;  /* errno is that of the failed write */
    o->len = 0;
    return p->err;
}
static int px_vdprintf(px_wr_t wr, int fd, const char *fmt, va_list ap)
{
    struct px_out p;  /* not cleared: the 32 bytes were 327 of the 3,158 cycles of a printf() (thin-layers) */
    int n;
    p.o.buf = p.buf; p.o.len = 0; p.o.cap = sizeof(p.buf); p.o.flush = px_flush; p.o.ctx = &p;
    p.wr = wr; p.fd = fd; p.err = 0;
    n = kw_vfmt(&p.o, fmt, ap);  /* flushes once more at the end */
    return p.err < 0 ? -1 : n;
}
int kw_posix_vdprintf(int fd, const char *fmt, va_list ap) { return px_vdprintf(kw_posix_write, fd, fmt, ap); }
#if KW_CFG_USERSPACE  /* unprivileged entries: the same code, its I/O through the gate stubs */
int kw_user_vdprintf(int fd, const char *fmt, va_list ap) { return px_vdprintf((px_wr_t)kw_gate_write, fd, fmt, ap); }
#endif
```

`printf dprintf vprintf puts putchar` are built on `px_vdprintf()` / `wr` in both flavours; `getchar` reads one byte with
`kw_posix_read` or `kw_gate_read`; `perror` reads errno through `kw_posix_errno` or `kw_gate___errno`. `vsnprintf` passes its buffer
with `cap = min(size - 1, 65535)` and `flush == NULL`: what does not fit is counted and not stored; it terminates at `min(count, cap)`. A `ufn` entry and everything it calls use only the
stack, constants and gate stubs: no firmware variable (checked: 6.4, U10).

### 4.4 Time (`kw_posix_time.c`)

```c
#define PX_TICK_NS (1000000000u / KW_CFG_TICK_HZ)  /* exact: KW_CFG_TICK_HZ divides 1000000 */
/* n / d for d < 2^31, quotient below 2^32 (46 / 50 bytes [T]). 64 turns of: r = r << 1 | top bit of n;
 * n <<= 1; q <<= 1; if (r >= d) { r -= d; q |= 1; }.  *rem = r. */
static uint32_t px_div(uint64_t n, uint32_t d, uint32_t *rem);
int kw_posix_clock_gettime(kw_clockid_t clock, struct kw_timespec *ts)
{
    uint32_t us;
    if (clock != KW_CLOCK_REALTIME && clock != KW_CLOCK_MONOTONIC)
        return kw_px_seterr(KW_PX_EINVAL);
    ts->tv_sec = px_div(kw_time_us(), 1000000u, &us);
    ts->tv_nsec = (long)(us * 1000u);
    return 0;
}
/* px_sleep(sec, nsec): the seconds in pieces of at most 0x7FFFFFFF / KW_CFG_TICK_HZ with kw_thread_sleep(s *
 * KW_CFG_TICK_HZ); then kw_thread_sleep((nsec + PX_TICK_NS - 1) / PX_TICK_NS + 1): the + 1 is the tick in
 * progress. Result 0, or kw_px_fail() of the last sleep. */
```

`nanosleep`: `EINVAL` for `tv_sec < 0` or `tv_nsec` outside 0..999999999; seconds above 0xFFFFFFFF count as 0xFFFFFFFF; `*rem = {0, 0}`.
`usleep(us)` = `px_sleep(us / 1000000, us % 1000000 * 1000)`, `sleep(s)` = `px_sleep(s, 0)`. An absolute time `abs` (4.5) becomes
ticks in steps that cannot overflow: `tv_nsec` outside 0..999999999 or `tv_sec < 0`: `EINVAL`. `now = kw_time_us()`, split by `px_div`
into seconds and microseconds. `ds = abs.tv_sec - now_sec` is compared as 64-bit seconds BEFORE anything is multiplied: `ds < 0`, or 0
with the sub-second part not later: already past, the wait is tried with `KW_NO_WAIT` and `KW_EAGAIN` is reported as `ETIMEDOUT` (BR
trap 12). `ds > (KW_FOREVER - 3) / KW_CFG_TICK_HZ`: `KW_FOREVER - 1` ticks (a time like `tv_sec = INT32_MAX` means "never" and must
not turn into a short wait or `KW_NO_WAIT`). Else `ds x KW_CFG_TICK_HZ` plus the difference of the sub-second parts (it may be
negative) rounded up to ticks, plus 1 for the tick in progress, as in `px_sleep()`: `ETIMEDOUT` never comes before `abs`.

### 4.5 Threads and synchronisation objects (`kw_posix_thread.c`)

```c
struct px_thread { kw_thread_t t; void *ret; uint8_t proc; uint8_t detached; uint8_t st; uint8_t gen;
#if KW_CFG_USERSPACE
                   uint8_t kstack[KW_CFG_USER_KSTACK_SIZE]; struct kw_arch_uthread u;  /* in this order */
#endif
};  /* proc 0 = free. st: 0 running or ended, 1 being joined, 2 starting (kw_thread_create() has not returned), 3 being
    * reaped. Handle = gen << 8 | index + 1 */
struct px_sync { kw_sem_t sem; uint16_t waiters; uint8_t type; uint8_t proc; };  /* 36 bytes; type 0 = free, 1 mutex, 2 condition, 3 semaphore. Handle = index + 1 */
static struct px_thread px_thr[KW_CFG_POSIX_THREAD_MAX];
static struct px_sync   px_obj[KW_CFG_POSIX_SYNC_MAX];
```

- *Object from a handle word* `h` of type `ty`: `v = *h`; if `v == KW_PX_STATIC_INIT` and `ty` is mutex or condition: take a free object
  under `kw_px_lock` (`type = ty, proc = caller's`, `kw_sem_init(&sem, ty == mutex, ty == mutex ? 1 : 0)`), then
  `kw_atomic_cas((kw_atomic_t *)h, KW_PX_STATIC_INIT, index + 1)`; if the exchange fails another thread was first: free the object and read
  `*h` again (two cores cannot both install one, BR trap 10). Valid: `1 <= v <= KW_CFG_POSIX_SYNC_MAX`, `type == ty`,
  `proc == caller's px_proc`; else `EINVAL`.
- *Mutex:* lock = `kw_sem_take(sem, KW_FOREVER)`; trylock = `KW_NO_WAIT` (`KW_EAGAIN` -> `EBUSY`); unlock = `kw_sem_give()`
  (`KW_EAGAIN`, the maximum 1 is reached: `EPERM`); destroy: `EBUSY` unless a `kw_sem_take(KW_NO_WAIT)` succeeds, then `type = 0`.
- *Condition:* wait(c, m, ticks): under `kw_px_lock` `c->waiters++`; `kw_sem_give(m)`; `r = kw_sem_take(&c->sem, ticks)`; if `r != KW_OK`:
  under `kw_px_lock`, if `c->waiters != 0` then `c->waiters--` (nobody chose this waiter: `ETIMEDOUT`); else a signal has already counted
  it out and its token is there or is being given: `kw_sem_take(&c->sem, KW_FOREVER)` takes it (the signaller gives it without
  waiting in between) and the result is 0. Then `kw_sem_take(m, KW_FOREVER)`. signal: under `kw_px_lock`
  `n = c->waiters ? 1 : 0; c->waiters -= n`; then `n` x `kw_sem_give(&c->sem)`; broadcast: `n = c->waiters; c->waiters = 0`.
  Invariant: tokens given or owed + `waiters` = threads between their `waiters++` and their return, and every returning thread
  removes exactly one of the two. So no wake-up is lost and no token is left behind. (The first version left the token of a waiter
  that timed out while it was being signalled; the next waiter took it at once and `waiters` stayed 1 with nobody waiting, so
  `pthread_cond_destroy()` answered `EBUSY` for the rest of the program.)
- *Semaphore:* `kw_sem_init(&sem, value, 0x7FFFFFFF)`; `post`: `KW_EAGAIN` -> `EOVERFLOW`; `getvalue` reads the kernel's count.
- *create:* `EPERM` for a caller with `px_proc == 0` (`proc` 0 means "free"). In ONE hold of `kw_px_lock`: pick at most one object to reap
  (`proc != 0`, `detached`, `st == 0`: `st = 3`) and take a free one (`proc` = the caller's, `gen++`, `ret = NULL`, `detached` from the
  attribute, `st = 2`). Reaping, outside the lock: `kw_thread_join(&t, KW_NO_WAIT)`; `KW_OK`: `proc = 0`, else `st = 0` again. No
  free object: once more after the reaping, then `EAGAIN`. An object with `st != 0` is never reaped, joined or taken, so two
  creators cannot reap one object, nobody reaps an object that is being started, and no state of the previous user survives.
  Stack `[lo, hi)` = `stackaddr` rounded up to 32, `stackaddr + stacksize` rounded down to 16; `EINVAL` if `stacksize < 256` or
  `hi - lo < KW_ARCH_STACK_MIN_WORDS x 4 + 48` (16 for the record, up to 32 of rounding; 336 B on FPU kinds, where the kernel's
  minimum is 288). Without isolation: a record `{ fn, arg, slot }` in the top 16 bytes and `kw_thread_create(&t, "pthread", px_entry,
  record, lo, hi - 16 - lo, the caller's base_prio, KW_AFFINITY_ANY)`; `px_entry` sets `px_proc = slot` and `KW_PXT_POOL`, calls
  `fn(arg)`, then `kw_posix_pthread_exit()`. With isolation: `EINVAL` unless `kw_user_ok(p, lo, hi - lo, 1)` and
  `kw_user_ok(p, fn, 2, 0)`; then `kw_user_thread_create(&t, kstack, "pthread", fn, arg, 0, lo, hi, prio, kw_gate_pthread_exit, slot,
  0)`: a returning `fn` enters the gate of `pthread_exit` with its result as argument. `kw_thread_create()` failed: under the lock
  `proc = 0`; result `EINVAL` for `KW_EINVAL`, else `EAGAIN`. Succeeded: `st = 0` under the lock, then `*th`.
- *exit:* in a pool thread `ret` is stored in its object and `kw_thread_exit()` ends it; else `kw_posix_exit(0)`. *join:* handle valid,
  not detached, not the caller, `st == 0` (then `st = 1`, in the same hold of the lock); `kw_thread_join(&t, KW_FOREVER)`; `*ret`; `proc = 0`.

### 4.6 Isolation: layout of a program and its regions (`kw_user.c`, `kw_arm_user.c`) [T]

```
block:  [struct kw_mod][kw_thread_t][struct kw_uhead][kernel stack][struct kw_arch_uthread] | pad | text | data | bss | pad | guard 32 | stack | pad
                                                                                        kend ^   ^t_lo  ^image  ^d_lo        ^ustack_lo    ^ustack_hi  ^d_hi
user rights:                              none                                          | none| read, execute |      read, write      (guard: none)    |
```

```c
#define UP(x, g) (((x) + (g) - 1u) & ~((uintptr_t)(g) - 1u))
static uint32_t ux_sizes(const kw_mod_header_t *h, uint32_t *text, uint32_t *stack_off)
{
    *text = 4u * h->text_words;
    *stack_off = (uint32_t)UP(4u * ((uint32_t)h->image_words - h->text_words + h->bss_words), 32u);
    return *stack_off + 32u + 4u * h->stack_words;  /* bytes from d_lo: data, .bss, guard, the stack the file asks for */
}
int kw_user_block_bytes(const kw_mod_header_t *h, uint32_t *bytes)
{
    uint32_t text, off, data = ux_sizes(h, &text, &off), g = kw_arch_user_grid(text, data);
    if (text & ((1u << h->align) - 1u))
        return KW_ENOEXEC;  /* the image could not keep its alignment (CR-MS-4) */
    *bytes = (g - 8u) + (uint32_t)UP(text < KW_ARCH_USER_RED ? KW_ARCH_USER_RED : text, g) + (uint32_t)UP(data, g);
    return KW_OK;
}
void kw_user_place(struct kw_uhead *uh, uintptr_t kend, const kw_mod_header_t *h)
{
    uint32_t text, off, data = ux_sizes(h, &text, &off), g = kw_arch_user_grid(text, data);
    uh->t_lo = UP(kend, g);
    uh->d_lo = uh->t_lo + UP(text < KW_ARCH_USER_RED ? KW_ARCH_USER_RED : text, g);  /* >= kend + red zone */
    uh->image = (uint8_t *)(uh->d_lo - text);  /* the END of the text lies on the grid */
    uh->ustack_lo = uh->d_lo + off;
    uh->ustack_hi = uh->d_lo + data;
    uh->d_hi = uh->d_lo + UP(data, g);
}

/* Arm: smallest region size 2^k (k >= 8) that holds both rounded parts; the grid is its eighth. */
uint32_t kw_arch_user_grid(uint32_t text, uint32_t data)
{
    uint32_t k = 8;
    for (;; k++) {
        uint32_t g = 1u << (k - 3u);
        if (UP(text < KW_ARCH_USER_RED ? KW_ARCH_USER_RED : text, g) + UP(data, g) <= (1u << k))
            return g;
    }
}
/* [lo, hi) on the grid 2^(k-3) with hi - lo <= 2^k: one or two regions of 2^k bytes with sub-regions. */
static uint32_t cover(uintptr_t lo, uintptr_t hi, uint32_t k, uint32_t attr, struct kw_arm_region *r)
{
    uint32_t size = 1u << k, g = size >> 3, n = 0;
    uintptr_t base = lo & ~(uintptr_t)(size - 1u);
    for (; base < hi; base += size, n++) {
        uintptr_t a = lo > base ? lo : base, b = hi < base + size ? hi : base + size;
        uint32_t s0 = (uint32_t)(a - base) / g, s1 = (uint32_t)(b - base) / g;  /* sub-regions s0 .. s1 - 1 stay on */
        r[n].rbar = (uint32_t)base;
        r[n].rasr = attr | ((0xFFu & ~(((1u << (s1 - s0)) - 1u) << s0)) << 8) | ((k - 1u) << 1) | 1u;
    }
    return n;
}
#define UX_TEXT (0x02000000u | KW_SOC_MPU_RAM_ATTR)  /* AP 010: privileged read-write, user read-only; executable */
#define UX_DATA (0x13000000u | KW_SOC_MPU_RAM_ATTR)  /* XN; AP 011: read-write for both */
#define UX_NONE (0x11000000u | KW_SOC_MPU_RAM_ATTR)  /* XN; AP 001: privileged only (stack guard) */
void kw_arch_user_regions(struct kw_px_proc *p)
{
    struct kw_arm_region tmp[4];
    uint32_t g = kw_arch_user_grid((uint32_t)(p->d_lo - p->t_lo), (uint32_t)(p->d_hi - p->d_lo));  /* same grid again */
    uint32_t k = 3u + (uint32_t)__builtin_ctz(g), i;
    uint32_t n = cover(p->t_lo, p->d_lo, k, UX_TEXT, tmp);
    n += cover(p->d_lo, p->d_hi, k, UX_DATA, tmp + n);  /* n <= 3: the whole span crosses at most one 2^k boundary */
    for (i = 0; i < 3u; i++) {
        p->regs.r[i].rbar = (i < n ? tmp[i].rbar : 0u) | 0x10u | (3u + i);  /* VALID, regions 3, 4, 5 */
        p->regs.r[i].rasr = i < n ? tmp[i].rasr : 0u;
    }
}
```

Run on the host for 164,430 combinations of text size, data size and block address [T]: never more than three regions, and for every
word from 600 B below to 600 B above the block the user's rights are exactly those of the picture. The guard of a user stack: PMSAv7
`rbar = ulo | 0x10 | 6`, `rasr = UX_NONE | (4 << 1) | 1` (32 B); PMSAv6 `rbar = (ulo & ~255) | 0x10 | 6`,
`rasr = UX_NONE | ((0xFF & ~(1 << ((ulo >> 5) & 7))) << 8) | (7 << 1) | 1` (256 B with one sub-region on), as AL 4.15 does.

### 4.7 Arm: system call and return (`kw_arm_user_asm.S`, `kw_arm_user.c`) [T: assembled for ARMv6-M and ARMv7-M]

```asm
kw_arm_svc:  @ vector 11; a thread always runs on PSP in this kernel
    mrs   r0, psp  @ frame of the caller: r0 r1 r2 r3 r12 lr pc xpsr
    push  {r4, lr}  @ EXC_RETURN stays on MSP
    bl    kw_arm_svc_c  @ moves PSP and changes CONTROL.nPRIV
    pop   {r4, pc}  @ thread mode, PSP, 8-word frame, on both ways
kw_arm_user_sysret:  @ the dispatcher returns here: privileged thread, r0 (r1) = result
    svc   #255
    b     .
    .global kw_arch_user_enter
    .thumb_func
kw_arch_user_enter:  @ a new user thread comes here, privileged on its kernel stack
    svc   #254
    b     .
```

```c
void kw_arm_svc_c(volatile uint32_t *frame)  /* handler mode */
{
    kw_thread_t *t = kw_thread_self();
    struct kw_arch_uthread *u;
    uint32_t n, *k;

    if (t->px_flags & KW_PXT_FAULT)
        return;  /* the SVC of a thread whose stacking for it faulted: see "A fault at a system call" in 4.9 */
    if (!(t->px_flags & KW_PXT_USER))
        kw_fatal_hook(2, t);  /* an SVC outside an isolated program: kernel misuse */
    u = KW_UTHREAD(t);
    if (t->px_flags & KW_PXT_UMODE) {  /* system call: continue privileged in kw_user_dispatch(n, frame) */
        /* The frame is memory of the program; a thread of it on another core can change it at any time.
         * The stacked pc is loaded once and only compared: the SVC instruction is never read. Stub n is
         * kw_gate_stubs + 4 * n, and its svc returns to + 2. Anything else, an svc in the program's own
         * text too, becomes 255, which is no gate: the dispatcher kills the program. */
        n = frame[6] - 2u - (uint32_t)(uintptr_t)kw_gate_stubs;
        n = ((n & 3u) || (n >> 2) >= kw_ngates) ? 255u : n >> 2;
        u->uframe = (uint32_t *)frame;
        k = (uint32_t *)(void *)u - 8;  /* a fresh frame at the top of the kernel stack */
        k[0] = n;
        k[1] = (uint32_t)(uintptr_t)frame;
        k[5] = (uint32_t)(uintptr_t)kw_arm_user_sysret;  /* lr */
        k[6] = (uint32_t)(uintptr_t)kw_user_dispatch & ~1u;  /* pc */
        k[7] = 0x01000000u;  /* xpsr: Thumb */
        t->px_flags &= (uint8_t)~KW_PXT_UMODE;
        kw_arm_psp_set((uint32_t)(uintptr_t)k);
        kw_arm_control_set(kw_arm_control_get() & ~1u);  /* nPRIV = 0, in force after the return */
    } else {  /* privileged; this frame lies on the kernel stack. Only the two ways into the program are allowed */
        n = ((const uint8_t *)(uintptr_t)frame[6])[-2];  /* the pc of privileged code: firmware text */
        k = u->uframe;
        if (n == KW_SVC_SYSRET) {
            k[0] = frame[0];  /* result; r1 for a pointer pair is copied too */
            k[1] = frame[1];
        } else if (n != KW_SVC_ENTER) {
            kw_fatal_hook(2, t);
        }
        t->px_flags |= KW_PXT_UMODE;
        kw_arm_user_load(t);  /* regions, if this core holds another program's */
        kw_arm_psp_set((uint32_t)(uintptr_t)k);
        kw_arm_control_set(kw_arm_control_get() | 1u);
    }
}
```

`kw_arm_control_get()`, `kw_arm_control_set()`, `kw_arm_psp_set(uint32_t)` are the accessors of `kw/arch/arm/sysreg.h`;
`kw_fatal_hook()` takes the thread as second argument. The arguments are read from the stacked frame, never from live registers
(BR 2.4), and the gate number from the stacked pc by comparison (the first version loaded the byte 2 below the stacked pc: on two
cores another thread of the program could point that load at an unmapped or a device address [R]). The program gets `r2 r3 r12 lr pc
xpsr` back from its own frame through the hardware's unstacking, done with the program's rights, and `r4-r11` are preserved by the C
code in between: no kernel value reaches it. SVCall has the priority of PendSV (`SHPR2[31:24] = 0xFF`): it preempts no handler and
the switch never preempts it. **FPU builds** (assembled, never run): the entry passes `lr` as second argument and leaves with what
the C function returns. System call: `u->uexc = exc_return`; if its bit 4 is 0, `vstmia` of `s16-s31` into `u->fp`; leave with
`0xFFFFFFFD`. Return: if bit 4 of `u->uexc` is 0, `vldmia` from `u->fp`; leave with `u->uexc` (the hardware restores `s0-s15` and FPSCR
from the program's long frame). PendSV of such a build keeps EXC_RETURN in the context it saves on the thread's stack, which for a
thread preempted in user mode is memory of the program: another thread of it could write the word, and `bx lr` in handler mode with
a free value is a jump with full rights. With the option PendSV therefore restores `lr = 0xFFFFFFED | (saved word & 0x10)` (CR-AL-5).

### 4.8 The dispatcher (`kw_user.c`) [T: 412 / 404 B before the revision]

```c
static intptr_t ux_fail(uint32_t n, int e);
/* 1: a is an entry of kw_devices[] of this class (0: of any) that a built-in driver serves (IP-2) [92 B more on M0, 100 on M3] */
static int ux_dev_ok(uintptr_t a, uint32_t class_id)
{
#if KW_CFG_DRIVER_MODEL && KW_DT_NUM_DEVICES > 0  /* devicetree_generated.h */
    uint32_t k;

#if KW_DT_NUM_UNBOUND > 0
    for (k = 0; k < KW_DT_NUM_UNBOUND; k++)
        if ((uintptr_t)kw_unbound[k].dev == a)
            return 0;
#endif
    for (k = 0; k < KW_DT_NUM_DEVICES; k++)
        if ((uintptr_t)kw_devices[k] == a)
            return class_id == 0u || kw_dev_class[k] == class_id;
#else
    (void)a; (void)class_id;
#endif
    return 0;
}
intptr_t kw_user_dispatch(uint32_t n, const volatile uintptr_t *uf)
{
    kw_thread_t *t = kw_thread_self();
    const struct kw_px_proc *p = &kw_px_procs[t->px_proc - 1u];
    char str[2][KW_CFG_USER_PATH_MAX];
    uint32_t cp[8];  /* one input structure: 32 bytes */
    uintptr_t a[4];
    uint32_t i, ns = 0;
    const struct kw_gate *g;
    intptr_t r;

    if (p->killed) kw_thread_exit();
    if (n >= kw_ngates) kw_user_die();
    g = &kw_gates[n];
    for (i = 0; i < 4u; i++)
        a[i] = uf[i];  /* uf is volatile: every argument is loaded from the program's stack exactly once */
    for (i = 0; i < 4u; i++) {
        uint32_t kind = g->spec[i] >> 5, par = g->spec[i] & 31u;
        switch (kind) {
        case KW_GA_STR:
            r = kw_user_str(p, a[i], str[ns], KW_CFG_USER_PATH_MAX);
            if (r < 0) return ux_fail(n, (int)-r);
            a[i] = (uintptr_t)str[ns++];
            break;
        case KW_GA_INOPT:
            if (a[i] == 0) break;
            /* fall through */
        case KW_GA_IN:
            if (!kw_user_ok(p, a[i], 4u * par, 0)) goto fault;
            memcpy(cp, (const void *)a[i], 4u * par);
            a[i] = (uintptr_t)cp;
            break;
        case KW_GA_OUT:
            if ((a[i] & 3u) || !kw_user_ok(p, a[i], 4u * par, 1)) goto fault;  /* the service stores words through it */
            break;
        case KW_GA_RBUF: case KW_GA_WBUF:
            if (a[par] != 0 && !kw_user_ok(p, a[i], (uint32_t)a[par], kind == KW_GA_WBUF)) goto fault;  /* length 0: the
                                                     * service returns 0 and never looks at the pointer, as without isolation */
            break;
        case KW_GA_DEV:
            if (!ux_dev_ok(a[i], par)) goto fault;  /* a pointer of the program itself would be a jump through its own table */
            break;
        default:
            break;
        }
    }
    r = g->fn(a[0], a[1], a[2], a[3]);
    if (p->killed) kw_thread_exit();  /* no kernel mutex is held here */
    return r;
fault:
    return ux_fail(n, KW_PX_EFAULT);
}
/* A failure the dispatcher found, in the form the call itself uses (D26), so that a module file behaves the
 * same with isolation on and off. */
static intptr_t ux_fail(uint32_t n, int e)
{
    if (n >= kw_gate_style[2])
        return KW_EINVAL;  /* a native function with a KW_E* result; errno stays (IP-2) */
    if (n >= kw_gate_style[0] && n < kw_gate_style[1])
        return e;  /* pthread_*: the error number; errno stays */
    (void)kw_px_seterr(e);
    return n < kw_gate_style[0] ? -1 : 0;  /* 0: opendir() returns NULL */
}
int kw_user_ok(const struct kw_px_proc *p, uintptr_t a, uint32_t n, uint32_t wr)
{
    uintptr_t lo = wr ? p->d_lo : p->t_lo;
    return a >= lo && a <= p->d_hi && n <= p->d_hi - a;
}
```

`kw_user_str()`: `EFAULT` unless `t_lo <= s < d_hi`; copy bytes while `i < max` and `s + i < d_hi`; the NUL ends it with length `i`; `i == max`:
`ENAMETOOLONG`, else `EFAULT`. A service is called through `kw_gate_fn` although its own type has fewer, typed or variable parameters: on
AAPCS32 and ILP32 the first four integer or pointer arguments travel in the same registers in every case ([M] BR trap 20; unverified for RISC-V), and `kwgate.py`
admits no other kind. The variable argument of `open` is the SPEC behind the named ones (thin-layers: no `ioctl`, no `fcntl`, no spec `ioc`). `kw_px_seterr()` and `kw_posix_errno()`
use the `int` at the address `px_uerr` when the thread is `KW_PXT_USER`, else `px_errno` (13:25). `kw_syscall_gate_find()` is a binary search in `kw_gate_keys[]`. `uf` and `a[]` are `uintptr_t`, not `uint32_t`, because the host tests of 6.2 pass 64-bit pointers through the same code; on Arm the handler's `uint32_t *` frame is cast. Alignment: `in` data is copied with `memcpy()` and may lie anywhere; `out` pointers are tested above; the three own services apply the same test to `rem`, to `ret` and to the stack bounds. Without the test a pointer like `0x20004482` given to `clock_gettime()` faults in the privileged continuation (every unaligned word store on ARMv6-M, `strd` on ARMv7-M) and the default policy halts the system [R].

### 4.9 Arm: switch, core set-up, start, fault

```c
static struct { const struct kw_px_proc *proc; } ux_core[KW_CFG_NUM_CORES];  /* whose regions 3-5 the core holds */
void kw_arm_user_load(kw_thread_t *t)  /* handler mode; t is KW_PXT_USER */
{
    const struct kw_px_proc *p = &kw_px_procs[t->px_proc - 1u];
    const struct kw_arch_uthread *u = KW_UTHREAD(t);
    uint32_t c = kw_arch_core_id(), i;
    if (ux_core[c].proc != p) {
        for (i = 0; i < 3u; i++) {  /* all three off first: an old size or XN bit must never apply to a new base,
                                     * where it could lie over the code this handler runs (AL 4.15 does the same) */
            MPU_RNR = 3u + i;
            MPU_RASR = 0;
        }
        for (i = 0; i < 3u; i++) {
            MPU_RBAR = p->regs.r[i].rbar;  /* VALID + number select the region */
            MPU_RASR = p->regs.r[i].rasr;
        }
        ux_core[c].proc = p;
    }
    MPU_RBAR = u->guard.rbar;  /* the stack guard is the thread's. Not switched off first: its size never changes
                                * and it lies in a user stack, so the mixed state covers no code */
    MPU_RASR = u->guard.rasr;
}
void kw_arm_user_switch(kw_thread_t *next)  /* KW_ARCH_SWITCH_HOOK: in PendSV, kernel lock held */
{
    uint32_t c = kw_arm_control_get() & ~1u;
#if KW_CFG_MPU_STACK_GUARD
    kw_arm_mpu_guard(next);  /* region 0: for a user thread its KERNEL stack */
#endif
    if (next->px_flags & KW_PXT_USER) {
        kw_arm_user_load(next);
        if (next->px_flags & KW_PXT_UMODE)
            c |= 1u;
    }
    kw_arm_control_set(c);  /* per thread: EXC_RETURN carries no privilege (BR 2.4) */
}
```

No barrier is needed: both run in a handler and the exception return synchronises (BR 2.5). A switch to a kernel thread costs the
call and 10 instructions on Cortex-M0+ (disassembly of the printed hook [R]), to a user thread of the program the core holds 2
register writes more, to another program 14 writes [T before the revision: 36 + 92 B of code]; cycle counts are not known (6.6).

- **`kw_arch_user_core_init()`** (every core, from `kw_arch_start()` before the first switch and AFTER AL's `kw_arm_mpu_init()`, which
  writes `RASR = 0` to every region and would remove ours): `MPU_TYPE.DREGION < 8`: `kw_fatal_hook(5)`; write `RASR = 0` to regions
  1-7 (unknown after reset). Static regions over the firmware image `[B, E)`, `B = KW_DT_CODE_RAM_BASE`, `E = __kw_code_free_start`:
  the smallest `k >= 8` for which `B` is a multiple of `g = 2^(k-3)` and `E - B` fits `2^k` (none: `kw_fatal_hook(5)`). Regions
  1-2 = `cover(B, DOWN(E, g), k, UX_TEXT)`. Region 7 = the tail `[DOWN(E, g), A)`: one region of `g` bytes with sub-regions of
  `g / 8`, where `A = UP(E, g / 8)` is the value of `kw_arch_user_arena_start(E)`. For `k < 11` a region of `g` bytes has no
  sub-regions: no tail, `A = UP(E, g)` (at most 128 B). The module arena starts at `A` (CR-MS-6), so no `struct kw_mod`, thread
  object, kernel stack or data of any module lies under a static region. The RAM between `E` and `A` is lost: less than 1/64 of the
  region size (below 1 KB for an image of 32 to 64 KB, below 2 KB up to 128 KB). With regions 1-2 alone the static part ended at
  `UP(E, g)` and exposed the first 7 to 12 KB of the arena to every program [R]; starting the arena there instead would cost up to
  1/8 of the region. Then `MPU_CTRL = ENABLE | PRIVDEFENA` (HFNMIENA 0), `dsb`, `isb`; `SHPR2[31:24] = 0xFF`; FPU: `FPCCR = ASPEN`
  (LSPEN 0). The tail region is new in the revision and not yet run: the layout test of 6.2, U3 and U11 are its first runs.
- **`kw_arch_user_forget(proc)`**: if `ux_core[c].proc == proc`: `RBAR = 0x10 | n, RASR = 0` for n = 3..6, `proc = NULL`.
  `kw_user_proc_end(p)` runs it on every core with `kw_smp_call()` (directly with one core), so a stale execute-never region can never lie
  over memory that is later given to a driver module.
- **`kw_arch_user_thread_init(u, ...)`** writes only `*u` and the user stack. It must not touch the thread object: `kw_thread_create()`
  has not run yet, so `stack_base` and `stack_size`, on which `KW_UTHREAD(t)` depends, are not set, and `kw_thread_create()` later
  clears `px_uerr` [R: with `t` as argument the guard and the frame pointer went to address 0]. Guard values (4.6) into `u->guard`;
  `uexc = 0xFFFFFFFD`; `uframe = uhi - 40`, and the eight words there: `a0, a1, 0, 0, 0, ret | 1, pc & ~1, 0x01000000`;
  `u->uerr = (int *)(uhi - 4)`, and that word is set to 0.
- **`kw_user_thread_create()`**: `uhi &= ~7`; `u = kstack + KW_CFG_USER_KSTACK_SIZE`; `u->proc = slot`, `u->is_main = is_main`;
  `kw_arch_user_thread_init(u, ...)`; then `kw_thread_create(t, name, ux_entry, NULL, kstack, KW_CFG_USER_KSTACK_SIZE, prio,
  KW_AFFINITY_ANY)`: everything the new thread needs is complete before it can run. `ux_entry()` (privileged, kernel stack), with
  `u = KW_UTHREAD(kw_thread_self())`: `px_proc = u->proc`; `px_uerr = (uintptr_t)u->uerr`; `px_flags |= KW_PXT_USER` (and `KW_PXT_POOL`
  if `!u->is_main`); if the process is `killed` already, `kw_thread_exit()`; `kw_arch_user_enter()`: the SVC 254 path loads the
  regions and returns unprivileged to the prepared frame.
- **`kw_user_start(base, ...)`**: `slot = kw_posix_proc_start(base)`; the loader passes `m`, the start of the block, which is the
  `lo` the purge later looks for. `p->t_lo, d_lo, d_hi` from `uh`; `kw_arch_user_regions(p)`; build at the top of `[ustack_lo + 32,
  ustack_hi)`: `argv[]` with `argc + 2` entries and the strings (first the name), as MS's `start()` does (`KW_EINVAL` if fewer than
  128 B of stack remain); `uhi` = the lowest address used, rounded DOWN to 16 (the strings end at any byte; the errno word and the
  frame below it must be aligned); `kw_user_thread_create(t, (uint8_t *)(uh + 1), name, main_fn, argc + 1, argv, ustack_lo, uhi,
  prio, kw_gate_exit, slot, 1)`: returning from `main()` enters the gate of `exit` with the result. A thread has ONE errno word:
  the 4 bytes below its `uhi`.
- **Fault** (`kw_arm_fault()`, CR-AL-3): a fault with EXC_RETURN bit 3 set (thread mode) and `CONTROL.nPRIV == 1` is a program's.
  The fault record is filled from the stacked frame if `kw_user_ok(p, frame, 32, 1)`; AL's own test compares the frame with
  `stack_base` / `stack_size`, which describe the kernel stack of such a thread, and would report neither pc nor registers on
  ARMv6-M. `from_thread` and `recoverable` of the record are 1: the system goes on whatever the program did (IP-3). Then `kw_user_fault(t, &f)` (sets `p->killed`, calls the hook); `px_flags`: `KW_PXT_UMODE` off, `KW_PXT_FAULT` on;
  `CONTROL.nPRIV = 0`; a fresh frame at the top of the kernel stack, as for a system call, with `pc = kw_user_kill_self`; PSP = that
  frame; return `0xFFFFFFFD`, without asking `kw_fault_hook()`. This covers MPU violations, bus faults, undefined instructions,
  access to the system control space, a stack pointer that does not hold an exception frame (stacking error) and, on ARMv6-M, every
  HardFault of such a thread. Any other fault is handled as before.
- **A fault at a system call.** When the stacking of the SVC itself faults (a bad stack pointer, or an ordinary stack overflow that
  first shows here: the entry pushes 32 B), the fault handler runs first and SVCall stays pending (B1.5.11). It is taken right
  after the fault handler and before PendSV, with the fresh kernel frame on PSP. `kw_arm_svc_c()` sees `KW_PXT_FAULT` and returns
  at once, and the thread goes on into `kw_user_kill_self()`. Without that test the handler finds a privileged thread with a
  wrong number and halts the system [R: run on kwemu, with a test of the thread state in the place of the flag: program killed,
  system alive]. ARMv6-M cannot clear the pending bit (`SHCSR` is not accessible there), so the flag is the test.
- **`kw_user_kill_self()`** (thread, privileged, kernel stack empty, so no kernel mutex is held): `p->killed = 1`;
  `kw_posix_proc_kill(slot)` (4.2): every other thread of the program that holds no mutex is aborted (on another core: asked to go);
  one that holds a mutex is inside a system call and ends at the `killed` test behind its service; `kw_thread_exit()`. The main
  thread is dead after that, the program is `EXITED` with `KW_MOD_KILLED` and the loader reaps it. `kw_user_die()` is the same
  function. Written in the revision, not yet run (U4, U12).

### 4.10 Loader edits (`subsys/module/kw_module.c`, CR-MS-2), all inside `#if KW_CFG_USERSPACE`

```c
#define UHEAD(m)   ((struct kw_uhead *)(void *)(THREAD(m) + 1))
/* head_size():        ... + (type == KW_MOD_APP ? sizeof(kw_thread_t) + KW_USER_HEAD : 0u) */
/* image():            if (m->type == KW_MOD_APP) return UHEAD(m)->image;                    (first statement) */
/* header check, instead of the size line, for h->type == KW_MOD_APP:
 *                     r = kw_user_block_bytes(h, &size); if (r) return r; size += head_size(KW_MOD_APP);     */
/* after memset() of the head:
 *                     if (h->type == KW_MOD_APP) kw_user_place(UHEAD(m), (uintptr_t)m + head_size(KW_MOD_APP), h);  */
/* start(), program:   return kw_user_start(m, THREAD(m), UHEAD(m), m->name, fn_addr(m, h->entry), prio, argc, argv);
 *                     The block of 3.6 is not compiled: kw_user_start() alone reserves the process slot (IP-12). app_entry() is
 *                     not compiled either (it would be an unused static function)                                      */
/* RESOLVE():          already there (MS 4.4): kw_syscall_gate_find() for a program */
```

The firmware's `main()` gives `kw_mod_init()` the arena `[kw_arch_user_arena_start((uintptr_t)__kw_code_free_start),
__kw_code_free_end)` instead of starting at `__kw_code_free_start` (CR-MS-6; `samples/modhost/main.c`).
`.bss` clear, fix-ups, `kw_arch_code_sync()` and `kw_mod_base()` work unchanged on `image(m)` and the block; driver modules are loaded
exactly as without the option.

### 4.11 RISC-V (`kw_riscv_user.c`, changes to `kw_rv_trap`): written, NOT compiled

- `mscratch` = top of the current thread's kernel stack while it runs in U-mode, 0 in M-mode. Entry: `csrrw sp, mscratch, sp`;
  `bnez sp, from_user`; `csrrw sp, mscratch, sp` (from M: as today). `from_user`: `sp` is now the top of the kernel stack, which is the address of `struct kw_arch_uthread`. FIRST `sw tp, utp(sp)`,
  `sw gp, ugp(sp)`, `lw tp, hart(sp)`, `la gp, __global_pointer$`: AL's trap path uses `tp` as the pointer to the hart record from
  its first instructions and never saves `tp` or `gp`, a program can load both with any value, and the common path would then read
  and write through the program's value in machine mode. Then the frame of AL 3.3 goes on the kernel stack, the
  user's `sp` (now in `mscratch`) into its unused word at offset 120, `csrw mscratch, zero`, then the common path. The saved `mstatus`
  has MPP = 0, so the common exit returns to U-mode; for such a frame it first writes `mscratch = frame + KW_RV_FRAME`, stores `tp` into the `hart` word there (at EVERY exit to
  U-mode: the thread may resume on another hart), loads the program's `tp` and `gp` from `utp` / `ugp` and takes `sp`
  from offset 120.
- `ecall` from U (`mcause` 8, gate number in `t0`): `kw_rv_trap_c()` adds 4 to the frame's `mepc`; the exit does not pop the frame but
  leaves with `mepc = kw_rv_user_call`, MPP = 3, MPIE = 1, `a0 = t0`, `a1 = &frame->a0`, `sp = frame`. `kw_rv_user_call` (M-mode thread
  code, interrupts on) calls `kw_user_dispatch(a0, a1)`, stores the result in the frame's `a0`, masks interrupts and jumps to the common
  exit with that frame: one trap per system call. `mcause` 1, 5, 7 (PMP), 2, 4, 6 from a frame with MPP = 0 are the program's fault:
  `kw_user_fault()`, and the thread is aborted on its kernel stack.
- PMP entries: 0 OFF, `pmpaddr0 = KW_DT_CODE_RAM_BASE >> 2`; 1 TOR, R + X (`0x0D`), `pmpaddr1 = UP(__kw_code_free_start, grain) >> 2`;
  2 OFF, `t_lo >> 2`; 3 TOR, R + X, `d_lo >> 2`; 4 TOR, R + W (`0x0B`), `d_hi >> 2`. `kw_arch_user_core_init()` probes `pmpaddr0`
  (write ones, read back) for existence and grain (`kw_fatal_hook(5)` if absent or coarser than `KW_SOC_PMP_GRAIN`), writes entries 0-1,
  sets `mstatus.TW`, clears `mcounteren`. `kw_rv_user_switch(next)`: for a `KW_PXT_USER` thread of another program than the hart
  holds, three `csrw pmpaddr2..4` and one write of the configuration bytes of entries 2-4. `kw_arch_user_grid()` returns
  `KW_SOC_PMP_GRAIN`; there is no stack guard. Privilege travels in every frame's `mstatus`: nothing to do per switch.

### 4.12 `kw/heap_impl.h` (in the program) [T: `malloc` 100 / 96, `free` 16 / 16, `calloc` 76 / 38 B]

The header is `include/kw/heap_impl.h` (D3). In ONE source file: `#define KW_HEAP_BYTES 2048` (a multiple of 8, at least 32), then `#include <kw/heap_impl.h>`. The header defines
`static uint32_t kw_heap_w[KW_HEAP_BYTES / 4]` (8-byte aligned, in `.bss`) and the four functions. A block is one word (its size in bytes
with that word, a multiple of 8; bit 0 = in use) followed by the payload, which is 8-byte aligned because blocks start at word 1; the
last word of the array stays 0 and ends every walk. `malloc(n)`: `need = (n + 11) & ~7` (NULL if that wrapped); on the first call
`kw_heap_w[1] = KW_HEAP_BYTES - 8` (one free block); walk from word 1: a free block first swallows the free blocks behind it; the first
free block with `size >= need` is split when 8 or more bytes remain, marked used, and its payload returned; none: `errno = ENOMEM`,
NULL. `free(p)`: clear bit 0 of the word before `p`; NULL is ignored. `calloc`: overflow check, `malloc`, `memset`. `realloc(p, n)`
is printed below. Not safe for two threads at once: a program with threads defines `KW_HEAP_LOCK()`
and `KW_HEAP_UNLOCK()` (default: empty) with a pthread mutex. The code as compiled: `tmp-posix-isolation-w2/misc.c`
(without this `realloc()`, which is new in the revision and not yet compiled):

```c
void *realloc(void *p, size_t n)
{
    uint32_t old;
    void *q;

    if (!p)
        return malloc(n);
    old = (((uint32_t *)p)[-1] & ~1u) - 4u;  /* payload of the old block: its size word without the "in use" bit */
    q = malloc(n);
    if (!q)
        return NULL;  /* p stays valid and unchanged */
    memcpy(q, p, n < old ? n : old);
    free(p);
    return q;
}
```

### 4.13 Why it is correct (invariants)

1. (thin-layers) A file is open or closed under the file system's mutex only; `kw_fs_close()` of an object that is not open changes nothing, so a file is closed once whoever comes twice. No call reaches a file of
   another process: a number keeps its owner while a thread of the owner may still use it (4.1).
2. The kernel follows a program's pointer only after `kw_user_ok()` on the very value it then uses, and interprets (string, length,
   structure) only its own copy. It stores words only through pointers that are multiples of 4, and it never loads from an address the program chose without a check: the gate number comes from the stacked pc by comparison. `uframe`, `uerr` and the kernel stack are kernel data. On RISC-V `tp` and `gp` are the kernel's from the first instructions of a trap.
3. `CONTROL.nPRIV` is 1 exactly while the current thread has `KW_PXT_UMODE`: every place that changes the current thread (switch hook)
   or the flag (SVC, fault) writes both, in handler mode. Whenever nPRIV is 1, regions 3-6 of the core are the current thread's: the
   hook and the SVC 255 / 254 returns, the only ways into user mode, load them.
4. A handler writes at most `KW_ARCH_USER_RED` bytes below a user stack pointer that passed the hardware's stacking check; they lie in
   the program's own text or padding (4.6). What a handler reads BACK from a user stack are the program's own registers; the one word with kernel meaning, EXC_RETURN of an FPU build, is reduced to its bit 4 (CR-AL-5).
5. A program thread holds a kernel mutex only inside a system call, so it can be aborted in user mode or when blocked without one;
   `kw_thread_scan_range()` decides that on the thread's own core (AL 4.11).
6. The scan aborts a thread only where it holds no mutex, and the file system holds its mutex across every span in which a
   file object changes, so an abort never leaves a half-open littlefs object behind (4.2; thin-layers).
7. A fault in any thread of a program ends all its threads: the faulting thread aborts the others before it exits (D29), so no
   thread of the program can wait for ever for a dead one and the loader always sees the main thread end.

## 5. Configuration

`include/kw/kw_config.h`, block `/* ==== posix-isolation ==== */`, every option with an `@kwopt` comment (FD 2). Off, or 0, costs 0 B.

| Option | Type | Default | Effect | Cost when on (M0 / M3) |
|---|---|---|---|---|
| `KW_CFG_POSIX` | bool | 0 | tier 1 of D2; the image needs the components `posix posix_headers fmt` | about 2.4 KB (section 7; thin-layers [E]), RAM 24 B, 8 B per thread (12 with isolation) |
| `KW_CFG_POSIX_PROCS` | int 1..16 | 2 | programs running at the same time | 8 B of RAM each (isolation: 44) |
| `KW_CFG_POSIX_FILES` | int 0..8 | `KW_CFG_FS ? 2 : 0` | littlefs files open at once: the most that process 0 ever has open at one time plus those of the programs (4.1; thin-layers); 0: descriptors 0, 1, 2 only | about 670 B once; 168 + 2 B of RAM each, up to 8 more in `kw_file_t` (flag, list link) |
| `KW_CFG_POSIX_TIER2` | bool | 0 | tier 2 | about 800 B [E] |
| `KW_CFG_POSIX_THREADS` | bool | 0 | threads, mutexes, conditions, semaphores | about 1,100 B |
| `KW_CFG_POSIX_THREAD_MAX` | int 1..16 | 2 | thread objects | 176 B of RAM each (isolation: + kernel stack + 24) |
| `KW_CFG_POSIX_SYNC_MAX` | int 1..64 | 8 | mutexes + conditions + semaphores | 36 B of RAM each |
| `KW_CFG_POSIX_DIR`, `KW_CFG_POSIX_DIRS` | bool; int 1..4 | 0; 1 | directory reading; directories open at once | about 240 B; about 60 B of RAM each (`sizeof(kw_dir_t)` is 56 [R], plus the owner) |
| `KW_CFG_FMT_LL` | bool | 0 | `%lld %llu %llx` in `kw_vfmt()` (the shell's output too) | +112 / +96 B [P] and the 64-bit division helper |
| `KW_CFG_USERSPACE` | bool | 0 | isolation (1.2); the image also needs the component `user` | about 3.0 KB (section 7); RAM 4 B per core, and once less than 1/64 of the code RAM region (4.9) |
| `KW_CFG_USER_KSTACK_SIZE` | int 512..8192 | `KW_CFG_POSIX_FILES > 0 ? 2304 : 768` | kernel stack of every user thread, a multiple of 8; at most 35 B at its lower end are the guard (13:25) | that much RAM per user thread |
| `KW_CFG_USER_PATH_MAX` | int 16..128 | 64 | longest path of an isolated program, NUL included | twice that on the kernel stack during a call |

`KW_CFG_POSIX_FILES` follows `KW_CFG_FS`: files are a part of tier 1, not an additional
feature. `#error` rules at the end of the header: `POSIX_FILES > 0` without `KW_CFG_FS`; `POSIX_THREADS`, `POSIX_TIER2`, `POSIX_DIR`
or `USERSPACE` without `KW_CFG_POSIX`; `POSIX_DIR` without files or with `KW_CFG_FS_NAME_MAX > 63`; `USERSPACE` without `KW_CFG_MODULES`;
`USER_KSTACK_SIZE` not a multiple of 8. Two more rules cannot stand in this header, which is forced in before every other and sees neither
`kw_soc.h` nor `kw/cpu_kind.h` (FD: a rule in `kw_config.h` tests `KW_CFG_*` only; placed here the MPU rule fired on every chip and the
Cortex-M0 rule compared with an undefined macro [R]). They stand in `kw_arch_cpu.h` of `arch/arm` and `arch/riscv`, next to AL's rule for
`KW_CFG_MPU_STACK_GUARD`: `KW_CFG_USERSPACE` with `KW_CPU_KIND == KW_CPU_KIND_CM0`, or with `!defined(KW_SOC_HAS_MPU)` ("this chip
cannot isolate programs: no unprivileged mode or no MPU / PMP"); Arm also with `!KW_CFG_MPU_STACK_GUARD` ("isolation needs the guard below the
kernel stacks"; 13:25); RISC-V also with `KW_SOC_PMP_ENTRIES < 5` (it has no guard: there only the magic word tells of an overflow). `arch/sim` has no such
rule, so the host sets of 6.2 can set the option. `KW_CFG_POSIX=1` with `KW_CFG_MODULES=0` is legal (firmware code uses the calls, D1):
purge and the process calls are then not compiled (4.2). A module build sees none of these values (MS 13.2).

## 6. Test plan

### 6.1 Host: `tests/subsys/posix` (`kw_add_host_test(posix ... COMPONENTS ... posix fmt DTS full DT_OVERLAYS ...)`, variants c01 c02 c04 c16 c04t)

Models (thin-layers: the stream and seek devices of the former version are gone with the device descriptors): **File system**: `kw_ramdisk_init(&rd, mem, 512, 48)` +
`kw_fs_mount()`; its block device has a switch "hold this read, write or sync until released" (the caller then holds the file system's mutex). **Console**: BC's `xuart_model` as `stdout-path` in the area `posix_con`, elsewhere the null device. **Programs**: module
files built in the test (header and a one-word image) whose entry `kw_mod_host_fn()` maps to a host function: real loader, process
slot and purge. Every option of this area is on in these sets.

| # | Case | Expected |
|---|---|---|
| P1 | three opens with `KW_CFG_POSIX_FILES=3`; close the middle one; open; one open more | 3, 4, 5; 4 again; -1 `ENFILE` |
| P2 | `read` on -1, 3 (never opened, also directly after `kw_posix_init()`), 99, a closed number; `read` on a write-only, `write` on a read-only descriptor; `read` and `write` of 0 bytes with a NULL buffer on a good descriptor | each -1 `EBADF`; the medium is not touched; 0 without a call of the file system |
| P3 | open `""`, `/dev/uart0`, access mode 3, flags 0x10000 and 0x4000 (the former `O_NONBLOCK`), a file before `kw_fs_set_root()` | `ENOENT`, `ENOENT`, `EINVAL`, `EINVAL`, `EINVAL`, `ENOENT`; no slot stays taken |
| P4 | console area: `read(0)` with nothing there, fed from the handler, on a port with a receive ring; bytes fed before `kw_posix_init()`; `read(0)` while the port is suspended | returns after the feed; the first `read(0)` delivers them (INT-07); `ENODEV` |
| P5 | `lseek` on a file: `SEEK_SET 10`, `SEEK_CUR 6`, `SEEK_END -1`, before the start; on 0, 1, 2; whence 7 | 10, 16, size - 1, `EINVAL`; `ESPIPE`; `EINVAL` |
| P6 | `kw_posix_console()`: to a second port, to one that is not ready, to NULL | reads and writes go there, no register of the old port is touched (INT-07); `KW_ENODEV` and the old console stays; `write` returns its length |
| P7 | files: `O_CREAT|O_EXCL` twice; write, close, open, read; `O_APPEND`; `O_TRUNC`; one open file more than there are slots; `lseek`, `fstat`; `unlink`, open; `stat` of file and directory | `EEXIST`; contents equal; appended; length 0; `ENFILE`; size; `ENOENT`; `S_IFREG`, `S_IFDIR` |
| P8 | flag translation: `open()` of a file with each access mode and with each of `O_CREAT O_EXCL O_TRUNC O_APPEND`, `kw_fs_open()` wrapped by the test | the wrapper sees 1, 2, 3 and 0x0100, 0x0200, 0x0400, 0x0800 (`KW_FS_O_*`); a direct `kw_fs_open(.., KW_O_RDONLY)` (value 0) is `KW_EINVAL`, so a caller that CR-FS-1 forgot cannot pass unnoticed |
| P9 | a descriptor of program A used by a firmware thread and by program B; both write to 1 | `EBADF` twice; both outputs arrive |
| P10 | T1 is held inside `read` of a file; T2 closes the descriptor; release; T1 reads again | `close` returns after the release; T1 gets its bytes; then `EBADF`; the file was closed once |
| P11 | two threads close one descriptor at the same moment (c16, 1,000 rounds) | the file is closed exactly once per round; both results are 0 or `EBADF`; the object is usable afterwards |
| P12 | a program opens two files and returns 7 from `main()` | both closed before `kw_mod_wait()` returns; code 7; process slot and file slots free |
| P13 | a program blocked in `read(0)` is unloaded; another is unloaded while a thread of it is held inside `write` of a file | `KW_OK`, everything closed; `KW_ETIMEOUT` and state STUCK, then `KW_OK` after the release; `kw_mod_free_bytes()` as before the load |
| P14 | a third program with `KW_CFG_POSIX_PROCS=2` | the load fails with `KW_ENOMEM`; nothing leaks |
| P15 | two threads fail with different reasons; a successful call | each reads its own errno; errno unchanged by success |
| P16 | formatter: the shell's pinned line through `kw_posix_snprintf()`; 40 formats (`%05d` of -42, `%.3s`, `%*d`, `%X`, `%p`, `"%q rest %d"`); truncation; `dprintf` of 70 characters to a file; a failing write | `[3|y|  -42|7    |00ab|z|%]`; expected strings (`-0042`; the unknown one copied literally); full length returned, NUL at `size - 1`; writes of 32, 32, 6; -1 |
| P17 | console area: `printf("a\n")`; `getchar()` after a fed byte; area without console | the model received `a\r\n`; the byte; `write` returns its length, `read` 0 |
| P18 | `clock_gettime` at five virtual times (one above 2^32 us); clock 7; `nanosleep` of 1 tick + 1 ns; `tv_nsec` 1000000000; `usleep(0)`; `sleep(1)` | equal to `kw_time_us()`; `EINVAL`; at least 3 ticks pass; `EINVAL`; at least 1 tick; at least 1 s |
| P19 | threads: create and join; no stack in the attribute; a third thread; detach; two threads x 10,000 increments under a mutex; `trylock`; unlock of an unlocked mutex; a static initialiser first used by 16 threads at once; `signal`, `broadcast`, `timedwait` with a past time; semaphore counts; a thread ends with a locked mutex, then unload; a handle of another process | value returned; `EINVAL`; `EAGAIN`; object reused; 20,000; `EBUSY`; `EPERM`; one object, mutual exclusion holds; one / all wake; `ETIMEDOUT`; exact; no fatal hook and `KW_OK`; `EINVAL` |

Negative controls (must FAIL): P2 without `KW_PX_FREE` in `kw_posix_init()`; P26 with every slot freed at `close()` (a thread of process 0 that has passed the owner test writes into the other program's file; thin-layers); P19 with a store instead of the
compare-and-swap; P24 without the reset in
`kw_posix_proc_start()` and with reaping outside the lock; P25 with the first version's time-out branch.

| P20 | tier 2: `isatty` on 1 with and without a console, on a file; `fsync` and `fstat` on a file and on 1, with a console and on the null device (`fsync`: `EINVAL` both times; 13:25); `perror("x")` after a failed open; `mkdir`, `mkdir` again, a file in it, `rmdir` (not empty), `rename` over an existing file, `rename` of a missing one, `unlink`, `rmdir` | 1, 0 `ENOTTY`, 0 `ENOTTY`; 0 and the size, `EINVAL` and `S_IFCHR`; descriptor 2 got `x: error 2\n`; 0, `EEXIST`, 0, `EBUSY`, 0 and one file is left, `ENOENT`, 0, 0 |
| P21 | directories: `opendir` of a directory with three files and one sub-directory, `readdir` to the end, `closedir`; `opendir` of a missing path; `KW_CFG_POSIX_DIRS + 1` opens; `readdir` on a closed handle and on a handle of another process; a program is unloaded with a directory open | names and `d_type` as created, "." and ".." never, then 0; NULL `ENOENT`; NULL `ENFILE`; `EBADF` twice; `kw_fs_closedir()` ran once (wrapper), the object is free and the next `kw_fs_opendir()` on it works |
| P22 | `lib/libc` additions (host test of the library): `strtol` and `strtoul` with bases 0, 8, 10, 16, 36, signs, blanks, no digits, `end`, overflow both ways; `atoi`; `strrchr` (found, missing, the NUL); `strnlen` (shorter, equal, longer) | the values of the host's C library; on overflow `LONG_MAX` / `LONG_MIN` / `ULONG_MAX` and errno untouched |
| P23 | abort points of 4.2: littlefs is stopped on its mutex inside `kw_fs_open()` and `kw_fs_close()`, a thread is aborted between taking the slot and `kw_fs_open()` (test hook), and in each the program is unloaded | STUCK until the release where the mutex is held, then `KW_OK`; each file was opened and closed exactly once; the slots are free; the next `kw_fs_open()` on that object returns |
| P24 | reuse: program A ends with `killed` set (by the test), is reaped, and program B gets the same slot; a pool thread object after one join, and after a detached thread; `pthread_create` with 256 B of stack in a set whose `KW_ARCH_STACK_MIN_WORDS x 4 + 48` is larger, then with enough; 16 threads call `pthread_create` at the same moment with one free object (c16, 1,000 rounds); a firmware thread calls it | B runs and its calls work; a second join on the reused object works; `EINVAL` and the object is free again, then 0; exactly one succeeds and the kernel's thread list stays intact; `EPERM` |
| P25 | `timedwait` with `abs.tv_sec = INT32_MAX`; with `abs` one tick ahead; with `tv_nsec` 1000000000; a timed wait that races with `signal` 10,000 times (c16), then `pthread_cond_destroy` | still waiting after 100 virtual seconds; `ETIMEDOUT`, not before `abs`; `EINVAL`; destroy returns 0 every time |
| P26 | (thin-layers) slot rules: a program without threads closes a file and another program opens one; a program with threads closes a file; a firmware thread closes a file; then the program with threads ends | the slot is given to the other program; it stays with the program, whose next `open()` gets it; it stays with process 0; the program's slot is free |
| P27 | (thin-layers) `write(1, "a\nb\n\n", 5)`; `write(1, ...)` on a suspended console; on the null device | the model received `a\r\nb\r\n\r\n`, result 5; result = length; result = length |
| P28 | (IP-4; the derived-board case of this area, FRAME 8a) a board whose overlay leaves the console UART to a loadable driver (`DT_MODULES`): after `kw_posix_init()` `write(1)` and `read(0)`; the driver is registered; a byte is fed; the driver is unregistered while a thread waits in `read(0)`; registered again; a byte is fed | length and `ENODEV`; `read(0)` returns the byte; `ENODEV`; `read(0)` returns the byte again; no call of this layer in between |
| P29 | (IP-10) a program makes a thread that loops, writes a file and returns from `main()`; nobody has called `kw_mod_reap()` yet; the same with the thread held between taking a slot and `kw_fs_open()` (test hook) | the file has its contents on the medium; the thread's next `read()` of that number is `EBADF`; the held slot is not given out twice, and after the reap every file was closed once and all slots are free |

### 6.2 Host: `tests/subsys/user` (components `... posix fmt user`; `arch/sim` stand-ins) and tools

- The set has `KW_CFG_USERSPACE=1` (no CPU rule in `arch/sim`, section 5). `kwgate.py gen --arch host` writes the tables and C stubs
  (3.8), so the ufn entries link and a test calls a gate as `kw_gate_<name>(...)`.
- Layout: 2,000 seeded triples (text, data, address) and all sizes 4..512 in steps of 4: the properties of 4.6, with a model of PMSA
  rights written from BR 2.5 in the test. The static regions of 4.9 (Arm code compiled for the host with a register array) for 1,000
  image sizes: every byte of the image is readable and executable for a program, no byte from `kw_arch_user_arena_start()` on is,
  and that address lies less than 1/64 of the region size behind the image.
- `kw_user_ok`: first and last byte, one below, one above, `n = 0` at both ends, `a + n` wrapping (0xFFFFFFF0 + 0x20), write into text.
  `kw_user_str`: NUL as last byte of the program; none before the end (`EFAULT`); exactly `max` bytes without NUL (`ENAMETOOLONG`).
- Dispatcher with a process whose memory is an array of the test, over the real file and console layer: every gate of every `.gates` file with
  good arguments gives the result of the direct call; every pointer argument wrong in five ways (NULL, below, across the end, an address of the test's "kernel"
  array, and for every `out` pointer and the three own services a good address + 1 and + 2): `EFAULT` in the style of the gate and
  the service was not entered (counter). The styles: `opendir` with a bad pointer and with a 64-byte path returns NULL with errno;
  `pthread_mutex_lock` with a bad pointer returns `EFAULT` and errno is unchanged; `pthread_create(&t, NULL, ..)` returns `EINVAL`.
  `read` and `write` with length 0 and a NULL or wild pointer return 0, as without isolation; a path of 64 bytes without NUL: `ENAMETOOLONG`;
  `killed` set: the thread ends before and after the service; gate number `kw_ngates`: `kw_user_die()`.
- Device arguments (IP-2), with test gates `dev:serial` and `dev:any` over the devices of the test board: a device of the class; one of another class; one that waits for a loadable driver, also after it was bound; a structure of the test; NULL, address + 4:
  the service runs; else `KW_EINVAL`, errno unchanged, service not entered. The same source on a set without devices (`DTS none`): always `KW_EINVAL`.
- Process slots (IP-12): with `KW_CFG_POSIX_PROCS=1` one program is loaded and unloaded twice, with `KW_CFG_USERSPACE` 0 and 1: `KW_OK` each time; `kw_posix_proc_start()` twice with one base: `KW_EEXIST`.
- `test_kwgate.py`: each error of 3.8 from a three-line input; numbers do not depend on the order of the files; an export without a line, one with two lines and one with a gate and a `deny` line are errors, a `deny` line refuses the program (13:25); `dev:` with an unknown class, `ptr` on a device parameter, `gate:kw` on a result that is not `int`, `+NAME` without a gate line are errors (IP-2, IP-5);
  selection (IP-5): an image with `EXPORTS_FOR` one program that imports only `write()`: `kw_gate_keys[]` has one entry, `kw_gates[]` has `exit` and `write`, and the linked image has no `kw_posix_open`; with a program that imports only `printf`: `kw_gate_write` exists although `write` is no key; a list of groups without `posix`: no gate of it; the generated C compiles for Arm and, with `--arch host`, with the host compiler and `-Werror`.
  `test_posix_abi.py`: two objects made by arm-none-eabi-gcc from one list of about 90 constants, sizes and member offsets, once with
  newlib's headers and once with the SDK's: the `.rodata` bytes are equal.
  `test_posix_sdk.py`: one source that uses every function and macro of the SDK headers as a plain statement (`fflush(stdout);` ...)
  and one per header that includes only that header, compiled for cortex-m0 with the flags of a program (`-std=c11 -ffreestanding
  -Wall -Wextra -Werror`); a program that includes `<kw/heap_impl.h>` through an exported SDK directory; both include orders of
  `kw/kw_fs.h` and `kw/posix.h` (CR-FS-1).

### 6.3 Simulated Cortex-M0, isolation off (`tests/emu/test_posix_m0.py`, board `emu_m0`, label `emu`)

Firmware `modhost` with `KW_CFG_POSIX=1`, files on a RAM disk, the model UART as console. Programs of `tests/target/posix/`, each a plain
`main()`: `hello` (exact console text, CR LF), `args` (argc, argv, exit code), `cat` (create, write, close, open, `fgets`, `unlink`),
`sleepy` (virtual time between two `clock_gettime`), `heap` (1,000 `malloc` / `free` against a Python model of 4.12), `fault0` (errno of
five failing calls), `threads` (P19 in small), `streams` (`fopen fputs fputc fwrite fclose`, `fread fgets fgetc fseek ftell`, `fread`
with size 0, `realloc` growing, shrinking, of NULL, and failing with the old block intact), `dirs` (`mkdir`, files, `readdir`,
`rmdir`), `ask` (prints a prompt and reads a line with `fgets(stdin)`; the test types `abc` and CR as a terminal does: the program
gets `"abc\n"`, and nothing is echoed). The same `.kwm` files run on `emu_m0_s` (FRAME 8a: other RAM size and addresses, one core).

### 6.4 Simulated Cortex-M0+, isolation on (`tests/emu/test_user_m0p.py`, board `emu_m0p`, `Machine(mpu=True, unprivileged=True)`)

| # | Case | Expected |
|---|---|---|
| U1 | the programs of 6.3 (files of kind cortex-m0plus) on the firmware built with `KW_CFG_USERSPACE` 0 and 1 | byte-identical console output and exit codes |
| U2 | privilege at every instruction (emulator hook) | `nPRIV = 1` for every address inside a program's block, and outside it only in `.text.kw_gates`, pure and ufn functions |
| U3 | every exception return into user mode, one and two cores, with migration | regions 1-7 of that core equal the values the test computes itself from the block address |
| U4 | programs that: write kernel `.bss`; write their own text; jump into their stack; read another module's block; read 0x40000000; write `MPU_CTRL`; call `kw_thread_exit` by address; execute `svc #200`; recurse until the stack guard; set `sp` 16 B above `d_lo` and call `write`; use the stack down to 16 B above the guard and call `write` (the stacking of the SVC itself overflows) | each ends with code -128 and state `EXITED`, the hook reports it with the pc of the faulting instruction (compared with the program's map), the next program runs normally, `kw_mod_free_bytes()` returns to its value |
| U5 | each gate with a bad pointer; `clock_gettime`, `fstat`, `nanosleep(rem)`, `pthread_join(ret)` and a mutex handle at an odd address and at address + 2; a path without NUL | `EFAULT` in the style of the call / `ENAMETOOLONG`; no fault is taken in privileged code; the program continues and exits 0 |
| U6 | a program that imports `kw_thread_create`; a weak import of it | the load fails with `KW_ENOSYM`; the weak one is 0 |
| U7 | `cpsid i` followed by a loop | the tick goes on and a second thread runs (the write is ignored) |
| U8 | a program blocked in `read(0)` while another runs; then `rmmod` | the other finishes; `KW_OK`; block and slot free |
| U9 | preemption 4,000 times at the lowest stack pointer that still takes a frame | a checksum of the kernel part of the block never changes |
| U10 | ELF check: relocations of every pure and ufn function and of every function reachable from them (call graph from relocations and branch targets) | only to code, constants and gate stubs: no `.data` / `.bss`, no `kw_posix_errno` |
| U11 | derivative outside the tree `emu_m0p_s` (code RAM 96 K, data RAM 48 K, one core) | static regions 1, 2 and 7 use sub-regions and end less than 1/64 of the region size behind the image; the arena starts there; a program that reads the first word of the arena (the `struct kw_mod` of another module) is killed; U1-U9 pass unchanged |
| U12 | a worker thread faults while `main()` waits for it in `sem_wait()`; the same with `main()` in `pthread_join()` and in `read(0)`; started with the shell's `run` | the program ends with -128, the shell's prompt returns, slot, thread objects and block are free |
| U13 | two cores: a second thread of the program rewrites the stacked pc of a thread that is entering a system call (emulator hook between exception entry and the handler's first load) with an unmapped address, a device address and the return address of another stub | the handler never loads from outside the frame; the program is killed, or the other gate runs with its own checks; the system stays alive |
| U16 | (IP-2) a native program (no POSIX name) with a gated class function: on the device that `kw_dev_find()` gives; on a structure of its own whose table names a function of the program; a program that calls `kw_dev_is_ready()`, one that calls `kw_dev_get()` | works as unisolated; `KW_EINVAL` and no privileged instruction inside the program's block (hook of U2); both are refused at load with `KW_ENOSYM`, and run on the firmware built without isolation |
| U14 | a program is killed by a fault; the next program gets the same slot | it runs and exits with its own code |
| U15 | kernel stack overflow (13:25): a firmware of the test whose `kw_posix_write()` is wrapped by a function that takes more stack than `KW_CFG_USER_KSTACK_SIZE`, step by step from the top; one and two cores | the first write into the guard faults in privileged code, on the thread of the program: the fault hook gets that thread and the address inside its guard; `struct kw_uhead` and the thread object below keep their checksum. Negative control: with region 0 switched off by the test the checksum changes and no fault comes |

### 6.5 Builds

Every option alone and all together for `emu_m0p`, `ref_m3`, `ref_m4f`, `ref_m7f` with `-Werror`, size and instruction gates; `ref_m0`
with `KW_CFG_USERSPACE=1`, and a Cortex-M0+ SoC whose `kw_soc.h` says `#undef KW_SOC_HAS_MPU`, must stop with the `#error` of
`kw_arch_cpu.h` (negative controls); a Cortex-M0+ SoC that defines the macro must not. A derivative outside the tree with
`KW_CFG_POSIX_FILES=0`, and one with `KW_CFG_POSIX_TIER2=0`, link with the `CMakeLists.txt` of their base board unchanged, and their
`exports.keys` lack `unlink` / `fsync` (FRAME 8a; thin-layers: no edit, the lines stand inside the `#if`). An image with `KW_CFG_POSIX=1` and `KW_CFG_MODULES=0` links and prints
through `kw_posix_printf()`. An image without `/chosen/stdout-path` has the null device as descriptor 1. An image with `KW_CFG_POSIX=0` holds no symbol `kw_posix_*` / `kw_px_*`, and a program that uses only native functions imports none (thin-layers). With `KW_CFG_USERSPACE` 0 the linked image holds no symbol
matching `kw_user_|kw_gate_|kw_arm_svc|kw_arch_user_|kw_syscall_` and its `size.json` equals that of a tree without the isolation sources.

### 6.6 What cannot be verified without hardware

The ARMv7-M path (MemManage and CFSR, the 8-word region write, FPU frames with lazy stacking off): compiled only. All of RISC-V: not
compiled. Memory attributes and caches of a Cortex-M7 (`KW_SOC_MPU_RAM_ATTR`), also with several cores. Missing barriers (the simulator
does not model them). Cycle counts of a system call and of a switch. The real console UART. Written in the revision and not yet run anywhere: the tail
region, `kw_user_kill_self()`, the gate number from the stub's address, the file slots and the purge of thin-layers (4.1, 4.2, 4.7, 4.9); P23, P26, 6.2, U4 and
U11-U14 are their first runs.

## 7. Size estimates (firmware; nothing of this area exists in BL0 or BL1)

| Piece | M0(+) | M3 | Source |
|---|---|---|---|
| file slots, console, 5 calls, purge (thin-layers) | about 640 | about 650 | [E]: 1,430 before, without table, get / put / final, device branch, ioctl, device seek and the two mutexes |
| littlefs side with `unlink stat` (`KW_CFG_POSIX_FILES > 0`) | 650 | 650 | [R] 656 |
| `kw_vfmt()`; net of the shell's old formatter | 720; +190 | 770; +235 | [P] + [E] 60; [R] 729 |
| stdio wrappers | 380 | 390 | [R] |
| time; processes, errno, result table, exit | 288; 250 | 282; 250 | [R]; [R] 249 |
| `memchr strcpy strncpy strchr` kept by their exports | 100 | 100 | [E] |
| export table, 8 B x 27 (29 with files) | 216 | 216 | only names of groups the image takes |
| **tier 1 without files** (thin-layers) | **about 2,400** (was 3,190) | **about 2,450** (was 3,240) | [E]; with files + about 670; formatter counted net of the shell's; without the serial file operations of BC, which are gone |
| tier 2; threads; directories | 800; 1,100; 240 | 800; 1,050; 240 | [E] (580 + the three moved calls); [P] + exports + [E]; [P] + [E] |
| isolation: checks and dispatcher | 640 | 645 | [T] 494 / 492 + [E] 50 (alignment, failure styles) + 92 / 100 (device arguments, IP-2, compiled) |
| isolation: layout and regions | 570 | 580 | [R] 500 / 512 for the printed code + [E] 70 (tail region) |
| isolation: SVC, switch, region load | 330 | 356 | [T] 300 / 326 + [E] 30 |
| isolation: start of threads, core set-up, forget, fault, kill, gate lookup, ufn entries, loader edits, three services | 860 | 860 | [E] |
| isolation: tables for tier 1 with files (16 gates x 12 B with their stubs; 46 / 36 keys x 8 B; thin-layers) | 560 | 480 | |
| **isolation, tier 1** | **about 2,980** | **about 2,940** | about 1,290 / 1,330 of it measured |

[R] (form before thin-layers): the review transcribed 4.1 to 4.4 for Cortex-M0 (`-Os`) and found tier 1 at 3,280 / 3,950 B (M0) and 3,320 / 3,980 B (M3), a
third above the first version of this table, whose [P] numbers came from a probe without reference counts, purge, `fstat`, `fsync`,
`isatty` and console. An M3 row without a measurement of its own is set near the M0 value. Consequence drawn: `fstat`, `fsync` and
`isatty` moved to tier 2, so that tier 1 with files stays below the 4,000 B planned for the layer (D2).

RAM: tier 1 (thin-layers; 13:25): 4 (console) + 4 (lock) + 16 (two processes) + 340 (two file objects with their two bytes; up to 8 more each in `kw_file_t`) + 8 per thread. Isolation: 4 per core, 4 more per thread, 36 more per process slot, and per
running program its kernel stack (768 or 2,304) + 24 + the rounding of D28, and once less than 1/64 of the code RAM region between image and arena (4.9). Handler stack: the SVC path adds 40 B below the lowest
priority; `KW_CFG_HANDLER_STACK_SIZE` of the small profile (512) keeps 184 B for device handlers (of one priority level: dt-driver-model 4.2, INT-04) only if raised by 64 (CR-TB-1); a SoC that derives the core number from MSP needs a power of two there (AL) and takes 1024.
Module side: an import costs 4 B per function of the program that calls it (thin-layers; before 16 / 8 B per function used); `kw/heap_impl.h` 192 / 150 B [T]; the block of an isolated program is
its file sizes + `sizeof(kw_thread_t)` + 24 + kernel stack + 24 + at most 3 grid steps. Cortex-M0 has the POSIX layer only; FPU builds
add about 60 B [E]; RV32 is not measured.

## 8. Requires from other areas / Change requests to foundation designs

**Requires (as designed there; thin-layers):** `KW_DT_CONSOLE`; `kw_serial_read() _write()` (BC 3.3; INT-07: no start, no stop); `kw_fs_*` with R-FS-2 and R-FS-3 (4.1); `kw_mod_base()`, `kw_mod_exit()`, the purge call in every pass,
`RESOLVE()`, `kw_mod_host_fn()`, `exports.keys`, `exports.abi` (MS); `kw_thread_scan_range()` for ANY address range, `kw_smp_call()`,
the fault record and the return to thread mode of `kw_arm_fault()`, vector 11, `kw_fs_closedir()`, the accessors of `sysreg.h`, semaphores that may be destroyed after their wait (AL);
`SOURCES_IF` with an integer option (TB).

| Id | To | Change | Why / cost |
|---|---|---|---|
| CR-AL-1 | kernel (`kw.h`, `kw_kernel.c`) | the three thread fields and the three lines of 3.6 under `#if KW_CFG_POSIX`, `px_uerr` with its line also under `#if KW_CFG_USERSPACE` (13:25) | D7, D8; 8 B per thread only with the option, 12 with isolation |
| CR-AL-2 | arch Arm | `KW_ARCH_SWITCH_HOOK(next)` = `kw_arm_user_switch(next)` under the option (it calls `kw_arm_mpu_guard()` itself); `kw_arch_start()` calls `kw_arch_user_core_init()` on every core, after `kw_arm_mpu_init()`; the two `#error` rules of section 5 in `kw_arch_cpu.h` (Arm and RISC-V), tested with `defined(KW_SOC_HAS_MPU)`; the stack guard keeps region 0 and is required with the option: a third `#error` rule in `kw_arch_cpu.h` of Arm (13:25) | 4.9, D25 |
| CR-AL-3 | arch Arm (`kw_arm_fault.c`) | before `kw_fault_handle()`: a fault from thread mode with `CONTROL.nPRIV = 1` fills the record from the stacked frame if `kw_user_ok(p, frame, 32, 1)` (not by the `stack_base` test, which describes the kernel stack of such a thread), calls `kw_user_fault()`, clears nPRIV and `KW_PXT_UMODE`, sets `KW_PXT_FAULT` and returns to thread mode at `kw_user_kill_self()` on the kernel stack (4.9), in the place of AL's kill path; with the option and an FPU, `FPCCR.LSPEN = 0` | D29, D30; about 50 B |
| CR-AL-5 | arch Arm (PendSV of FPU builds) | with `KW_CFG_USERSPACE`: `lr = 0xFFFFFFED | (saved EXC_RETURN & 0x10)` instead of the saved word (two instructions); it writes 100 B below the hardware frame (`r4-r11`, EXC_RETURN, `s16-s31`), which is `KW_ARCH_USER_RED` | the saved word of a thread preempted in user mode lies on the program's stack; another thread of the program could make PendSV `bx` to any address in handler mode. 4 B |
| CR-AL-4 | arch RISC-V | `kw_rv_trap` as 4.11 (entry through `mscratch`, user `sp` in frame word 120, `ecall` from U; `tp` and `gp` saved in `struct kw_arch_uthread` and reloaded before anything else on entry from U-mode) | isolation on RV32; not compilable here |
| CR-MS-1 | modules (`kw_module.c`) | `app_entry()` and `start()` as 3.6 under `#if KW_CFG_POSIX && !KW_CFG_USERSPACE` (IP-12) | process slot, descriptors closed at return from `main()`; 16 B |
| CR-MS-2 | modules | the six edits of 4.10 under `#if KW_CFG_USERSPACE` | D28; about 120 B with the option |
| CR-MS-3 | modules (`cmake/module.cmake`) | `kw_image_exports()` calls `kw_user_gates(<image> <dir> "<groups>" "<module files>" <objects-var>)` behind the command `table` (thin-layers: no manifests; IP-5) when the image's `KW_CFG_USERSPACE` is 1 | generated tables |
| CR-MS-4 | modules (`kwmod.ld`, `kwmod.py`) | `__kwm_text_end` aligned to the larger of 8 and the image's alignment; `pack` REFUSES a program whose text is no multiple of the alignment it writes into the header | D28, D24: a file that builds loads with and without isolation (a program with an object aligned to 16 or 32, which a pthread stack invites, loaded only without); at most 4 B per module file, more only with such objects |
| CR-MS-5 | modules / libc | `exit` is the line `KW_EXPORT_AS(module, exit, kw_mod_exit)` of the loader inside `#if !KW_CFG_POSIX` (thin-layers); `lib/libc/include/stdlib.h` with the declarations of 3.3; `stdlib.c` | one `exit` per image |
| CR-BC-1, CR-BC-2 | - | void (thin-layers): no ioctl numbers, no `KW_O_NONBLOCK` | order of 11:24 |
| CR-MS-6 | modules (`samples/modhost/main.c`, and every firmware that calls `kw_mod_init()`) | with `KW_CFG_USERSPACE` the arena starts at `kw_arch_user_arena_start((uintptr_t)__kw_code_free_start)` | 4.9: else the first 7 to 12 KB of the arena lie inside the static regions and every program reads other modules; less than 1/64 of the region size of RAM |
| R-FS-2, R-FS-3 | file system (`kw_fs.h`, `kw_fs.c`; package TL5 of thin-layers) | the wrapper takes `fs->lock` itself instead of giving littlefs lock callbacks; `open` flag and early `f->fs` in `kw_file_t`; list of open objects, `uint32_t kw_fs_purge(uintptr_t lo, uintptr_t hi)`, `kw_fs_t *kw_fs_root(void)`, `void kw_fs_set_root(kw_fs_t *fs)` (the only call that names the root file system: 13:25) | 4.1, 4.2; 4 B per open object; about 90 B [E]. A module's own `kw_file_t` is closed by `kw_fs_purge()`, not by this layer |
| CR-FS-1 | file system (`include/kw/kw_fs.h`, `kw_fs.c`, `kw_fs_shell.c`, the module shell, `kw_fs_read_file()`, their tests; the example of MS 3.11) | `KW_O_*` -> `KW_FS_O_*`, `KW_SEEK_*` -> `KW_FS_SEEK_*` (values unchanged: littlefs'), `struct kw_dirent` / `kw_dirent_t` -> `struct kw_fs_dirent` / `kw_fs_dirent_t`; `kw_fs_open()` answers `KW_EINVAL` for access bits 0 | `kw/posix_abi.h` defines the same names with newlib's values and another `struct kw_dirent`: no source could include both headers (12 errors [R]), and `kw_posix_file.c`, `kw_posix_dir.c` and a firmware `main()` must. Rejected: `kw_fs_open()` taking the POSIX values (the file system would depend on a header of an optional layer, and the numbers of every existing caller would change silently: `KW_O_RDONLY` from 1 to 0). 0 B |
| CR-SH-1 | shell | `kw_shell_printf()` on `kw_vfmt()` with a buffer and a `flush` (3.4; thin-layers); the component `shell` needs `fmt` | D15 |
| CR-TB-1 | tree-build | components `fmt posix posix_headers user` in the lists of images that set the options; `KW_PROFILE_SMALL`: `HANDLER_STACK_SIZE=576` when `KW_CFG_USERSPACE=1` (1024 on a SoC that derives the core number from MSP, where AL demands a power of two); budgets of boards that switch the options on | section 7 |
| CR-TB-3 | tree-build (`kw_add_image()`) | argument `GATES <file>...`: gates files of the image itself, kept in the property `KW_SET_<name>_GATES`; `*.gates` files of a component are found beside its sources (IP-5) | exports of the group `app` have a place for their line |
| CR-TB-2 | - | void (thin-layers): no `EXPORTS_IF`; a line stands inside the `#if` of its option | D31 |
| CR-SH16-1 | `decisions/shared.md` 16 | `kw_posix_purge()` (thin-layers): "closes nothing while a thread of the PROGRAM with this block lives and returns their number plus the busy file slots; else closes what it opened and returns 0; may wait for the file-system mutex; a driver module closes its files in its `exit()`" in the place of "what the module with this block opened ... never blocks" | D7, D19: a driver's `init()` runs in the loading thread, so no owner can be derived for what it opens; a close that must not block cannot flush a file. Done: SH 16 says so |

Answers owed: BC R-PX-1: void (thin-layers). BC R-PX-2: D10. BC R-MS-1: kept by
`kw_thread_scan_range()`; D18 removes kernel mutexes from user mode. SH 16: 4.2 and CR-SH16-1. FD 4 still prints `KINDS` / `KIND` for `kw_component()`; the build core has neither (3.9).

## 9. Work packages

| WP | Content | Files | Needs |
|---|---|---|---|
| 1 | formatter, shell switch, P16, the shell's existing checks | `lib/utils/kw_fmt.c`, `kw/fmt.h`, `kw_shell.c` | F2 |
| 2 | ABI header, standard headers, export lines (thin-layers), `kw_posix_abi.c`, `test_posix_abi.py`, `test_posix_sdk.py`, libc additions (P22) | `kw/posix_abi.h`, `lib/posix/include`, `lib/libc` | F6 tool half (TL3a) |
| 3 | file slots and console (thin-layers), processes, errno, purge, P1-P6, P9-P15, P17, P23, P24 (slot), P26-P29; owns `kw_posix_int.h` and `kw/posix_proc.h` and writes every CALL of a hook; CR-FS-1 | `kw_posix_fd.c`, `kw_posix_proc.c`, `kw_posix_int.h`, `kw/posix_proc.h`, `tests/subsys/posix`, `kw_fs.h` and its callers | F5, F6, WP2; the serial class of BC (its W2); R-FS-2, R-FS-3 (TL5); CR-AL-1, CR-MS-1 |
| 4 | file hooks (P7, P8); stdio, with `perror` of tier 2 and with the ufn entries under `#if KW_CFG_USERSPACE`; time (P18) | `kw_posix_file.c`, `kw_posix_stdio.c`, `kw_posix_time.c` | WP1, WP3 |
| 5 | tier 2 (P20) in a file of its own, `kw_posix_tier2.c` (`fsync fstat isatty mkdir rmdir rename`, over `kw_px_file_at()` and the file hooks; thin-layers); threads with their purge hooks and the isolation branch of `pthread_create` (P19, P24, P25); directories with `kw_px_dir_free()` (P21) | `kw_posix_tier2.c`, `kw_posix_thread.c`, `kw_posix_dir.c` | WP3 |
| 6 | `heap_impl.h`, samples, 6.3 | `include/kw/heap_impl.h`, `samples/modules`, `tests/emu`, `tests/target/posix` | WP4, WP5, kwemu firmware of F4 / F6 |
| 7a | `kwgate.py`, the `.gates` files, with the `deny` lines of every component that exports (13:25; each area then owns its file), `test_kwgate.py` | `scripts`, `lib/*/*.gates`, `kernel/*.gates`, `drivers/*/*.gates`, `subsys/*/*.gates`, `tests/tools` | F6 tool half |
| 7b | `kw_user.c` with the three services, sim stand-ins, 6.2 | `subsys/user`, `arch/sim` | WP3, WP7a; for the whole gate list WP4 and WP5 |
| 8 | Arm isolation, loader edits, 6.4, 6.5 | `arch/arm/kw_arm_user*`, CR-AL-2, -3, -5, CR-MS-2 to -4, -6 | WP7b, F4, `emu_m0p` |
| 9 | RISC-V isolation (written only) | `arch/riscv` | WP7b |
| 10 | `doc/posix.md`, option texts | `doc`, `kw_config.h` | all |

WP 1, 2 and 7a can start at once and in parallel. 4 and 5 are parallel after 3 and edit no common file: every call across files goes
through a hook of `kw_posix_int.h`, which WP3 writes and calls against the empty forms. 7b needs 3 (6.2 runs over the real file and console
layer); 6 follows 4 and 5; 8 and 9 are parallel after 7b.
One integrator each for: `kw.h` + `kw_kernel.c` (CR-AL-1), `kw_module.c` + `kwmod.ld` + `module.cmake` (CR-MS), the Arm files of AL
(CR-AL-2, -3), `kw_shell.c`, `kw_config.h`, `lib/libc`, the CMake lists and budgets (CR-TB-1), `decisions/shared.md` 16 (CR-SH16-1).

## 10. Needs confirmation (hardware owner; the default used is in brackets)

1. Do the chip's Cortex-M0+ cores have the unprivileged extension and the MPU, and the M3 / M4 / M7 cores an MPU with at least 8 regions?
   [isolation is offered only where `kw_soc.h` defines `KW_SOC_HAS_MPU`; a plain Cortex-M0 can never isolate]
2. RISC-V: U-mode, number of PMP entries and grain? [16 entries, 4 bytes; fewer than 5 entries: no isolation]
3. Cache and share attributes of code RAM and of the module arena on a Cortex-M7, and with several cores? [`KW_SOC_MPU_RAM_ATTR` =
   normal memory, write-through, not shared]
4. May a program read the firmware's code and constants (does the firmware image hold secrets)? [yes, it may read them; no secrets]
5. In which RAM does the module arena lie, and is data RAM executable? [in the unused code RAM behind the image. The static regions
   end at `kw_arch_user_arena_start()`, less than 1/64 of the region size behind the image, and the arena starts there (4.9,
   CR-MS-6), so no module is readable by another program]
6. The console UART is unknown (tested on BC's model UART). Input policy: the shell does not read while `run` waits, a background
   program must not read the console. [accepted]
7. Is there, or will there be, a wall clock? [no: `CLOCK_REALTIME` is the time since start]
8. Sizes: 2 files (thin-layers: a descriptor is a file slot), 2 programs at once, kernel stack 768 / 2,304 B, path 64 B. [as stated]
9. RISC-V toolchain: its C library's numbers are not ours to check, and "variable arguments use the same registers" is [M]. [the SDK
   headers define everything; the gate for `open` relies on the rule]
