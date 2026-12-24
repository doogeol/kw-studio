# kw-rtos design: applications without POSIX (`native-apps`)

Order of the owner, 2026-12-24 17:26; frame: `decisions/shared.md` entry 17:35. Not implemented. **[T]** compiled or run for this design in
`tmp-native/` (arm-none-eabi-gcc 13.3 `-Os`, flags of board `ref_m3`; instructions counted on a Cortex-M3 of QEMU `mps2-an385`, `-icount`,
200 `nop` read as 203); **[M]** measured elsewhere; **[E]** estimate. "x / y" = Cortex-M3 / Cortex-M0.

## 0. Result

Everything an application does has a native call (section 1). Missing were only: formatted text (2), entry and exit of a built-in application
(3), the console device for a module, error text, nine C names exported only with POSIX. New code [T]:

| Piece | Bytes M3 / M0 |
|---|---|
| `kw_vfmt()` (exists; shell and POSIX share it; stack 88) | 756 / 807 |
| `kw_vsnprintf()`, `kw_snprintf()` | 94 / 94 |
| `kw_vprint()` with its flush | 94 / 98 |
| `kw_serial_write_text()` (the LF loop of POSIX `write(1)`, moved) | 100 / 92 |
| `kw_serial_vprintf()`, `kw_serial_printf()`, `kw_printf()` | 106 / 102 |
| `kw_console_dev()`; line lock and unlock | 8; 48 / 8; 52 |
| `kw_apps_start()`, entry, `kw_app_exit()`; per application | 158 / 146; 24, RAM 164 + stack |
| `kw_err_text()` (the shell's `err_name()`, moved; 271 B are text) | 314 / 318 |
| POSIX `printf vprintf dprintf vdprintf snprintf vsnprintf` | 262 -> 98 / 266 -> 102 |

Instructions on the M3, two stand-in serial writes of 15 each included [T]: `kw_printf("%d\n", 12345)` 534; POSIX `printf()` over the same
body 530; 43 characters with four conversions 1,948; `kw_snprintf(buf, 64, "%d", 12345)` 351.

## 1. What an application does

Group = the word for `EXPORTS`. "ok" = in code or in a design. Isolated programs: 3.3.

| Does | POSIX | Native | Group | State |
|---|---|---|---|---|
| threads | `pthread_*`, `sched_yield` | `kw_thread_create()` on its own object and stack, `_join _exit _yield` | `kernel` | ok |
| stop, exit | return, `exit abort` | return from the main function; `kw_app_exit(code)` | `module` | **missing**: 3.1 |
| time, sleep | `clock_gettime usleep sleep` | `kw_time_us() kw_uptime_ms()`, `kw_thread_sleep(KW_MS(n))` | `kernel` | ok |
| locks, messages | `pthread_mutex_* _cond_*`, `sem_*`; none | `kw_mutex_*` (inheritance, nesting), `kw_sem_* kw_cond_*`; `kw_msgq_* kw_queue_* kw_pipe_*` | `kernel`, `ipc` | ok |
| memory | `malloc free` (`kw/heap_impl.h`) | static objects; `kw_pool_*`, `kw_heap_*` over its own array | `ipc` | ok; no heap of the firmware |
| files, directories | `open read write lseek close stat mkdir ...` | `kw_fs_open _read _write _seek _close _stat _remove _mkdir _opendir ...` on `kw_fs_root()`, with its own `kw_file_t` | `fs` | ok |
| console | `write(1) puts`, `read(0) getchar` | on `kw_console_dev()`: `kw_serial_write()`, `kw_serial_write_text()`, `kw_serial_read()` (not beside a shell on it) | `serial` | **two missing**: 2 |
| formatted text | `printf dprintf snprintf`, their `v` forms | `kw_printf() kw_serial_printf() kw_snprintf()`, their `v` forms, `kw_vprint() kw_vfmt()` | `text` | **missing**: 2 |
| strings, numbers | `mem* str* strtol strtoul atoi`, `ctype.h` | the same names: C, not POSIX (`lib/libc`) | `libc` | **nine export lines** stand behind `#if KW_CFG_POSIX` / `_TIER2` (`memchr strcpy strncpy strchr strnlen strrchr strtol strtoul atoi`): the `#if`s go (72 B of table); `ctype.h` (inline) moves to `lib/libc/include` |
| devices | none (no path, no `ioctl()`) | `kw_dev_find("alias")`, `kw_dev_get() _put()`, then the class (`kw_serial_* kw_i2c_* kw_spi_* kw_flash_* ...`) | `device`, class | ok: the only way |
| arguments, result | `main(argc, argv)` | `int f(int argc, char **argv)` named by `KW_APP()`; `kw_mod_wait()`, `kw_app_result()` | - | **built in missing**: 3.1 |
| asynchronous events | none | `kw_evt_*`, `kw_thread_notify()`, `kw_poll()`, `kw_timer_*`, `kw_work_*`, receive callbacks | `kernel`, `ipc`, class | ok |
| error text | `errno`, `perror` | the result is the code (`KW_E*`); `kw_err_text(code)` | `text` | **missing**: below |

```c
/* include/kw/kw_err.h, added; lib/utils/kw_err.c (component err), KW_EXPORT(text, kw_err_text). The shell calls it. */
/* English text of a result code ("ok", "timeout", "no such device", ...); "failed" for a number that is no code.
 * A constant string. Any context. */
const char *kw_err_text(int code);
```

## 2. Formatted text

One formatter (`kw_vfmt()`), one body that owns the buffer (`kw_vprint()`), three places for the text. No heap, no static buffer: 32 bytes
on the caller's stack. Component `fmt` gets the first four functions, a new component `print` (`lib/utils/kw_print.c`; needs `fmt` and the
serial class) the print functions. One new group, `text` (with `kw_vfmt`); no new option.

```c
/* include/kw/fmt.h, added. KW_PRINTF(a, b) is __attribute__((format(printf, a, b))): a wrong argument does not
 * compile. On Arm uint32_t is unsigned long: write "%lu" or PRIu32. */
struct kw_device;

/* snprintf() of C on kw_vfmt(): at most size - 1 characters and a NUL; size 0 writes nothing (buf may be NULL).
 * Returns the length of the whole text: it was cut when the result >= size. Any context. Stack: 136 bytes (M3). */
int kw_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap);
int kw_snprintf(char *buf, size_t size, const char *fmt, ...) KW_PRINTF(3, 4);

/* Where kw_vprint() puts text: len is 1..32, buf is valid during the call only. A result < 0 ends the output. */
typedef int (*kw_print_fn)(void *ctx, const char *buf, uint32_t len);
/* Format, and hand the text to put(ctx, ...) in pieces of at most 32 characters: for a place of the caller's own
 * (a file, a protocol line that wants '\n' unchanged). Returns the length of the whole text, or the first negative
 * result of put(); no piece follows it. Context: that of put(). Stack: 184 bytes (M3) + put(). */
int kw_vprint(kw_print_fn put, void *ctx, const char *fmt, va_list ap);

/* Formatted text to a serial device; every '\n' leaves as CR LF. dev is not NULL.
 * Blocking as kw_serial_write(): a thread waits while the transmit ring is full; a caller that cannot wait
 * (handler, boot code, interrupts masked) sends polled, loses nothing and takes no lock.
 * One call is one piece: threads that call these three functions or kw_serial_write_atomic() never mix their
 * texts (one mutex for all ports, held for the whole call); a plain kw_serial_write() may fall in between.
 * Returns the length of the text, or the negative result of the write that failed (KW_ENODEV, KW_ETIMEOUT).
 * Not in a fault handler. Stack: 248 bytes (M3) + kw_serial_write(). */
int kw_serial_vprintf(const struct kw_device *dev, const char *fmt, va_list ap);
int kw_serial_printf(const struct kw_device *dev, const char *fmt, ...) KW_PRINTF(2, 3);
/* kw_serial_printf() on the console of the image. A board without console: KW_ENODEV, nothing is formatted. */
int kw_printf(const char *fmt, ...) KW_PRINTF(1, 2);

/* include/kw/drivers/serial.h, added (serial class, group serial) */
/* The device of /chosen/stdout-path; NULL: the board has none. A module cannot name KW_DT_CONSOLE. Any context. */
const struct kw_device *kw_console_dev(void);
/* kw_serial_write() with every '\n' sent as CR LF. Returns len, or the first negative result of kw_serial_write().
 * Blocking, contexts and mixing: those of kw_serial_write() (no line lock). */
int kw_serial_write_text(const struct kw_device *dev, const char *buf, uint32_t len);
/* serial_core.c, not exported: the mutex of kw_serial_write_atomic(). 1: taken; 0: the caller cannot block */
int  kw_serial_line_lock(void);
void kw_serial_line_unlock(int held);
```

`kw_vprint()` is `px_vdprintf()` of posix-isolation 4.3 with `put` in the place of `wr` and `fd`. **POSIX on top, one body each** [T `px_new.c`,
`px_old.c`]: `snprintf`, `vsnprintf` are export lines (`KW_EXPORT_AS(posix, snprintf, kw_snprintf)`); `kw_posix_vdprintf(fd, ...)` is
`kw_vprint(px_put, fd, ...)` with a `px_put` that calls `kw_posix_write()`; `write(1)` calls `kw_serial_write_text()` behind its descriptor
test. Behaviour and budgets of POSIX stay (no lock, mixing as N4 says).

## 3. One source: built in, module, isolated

```c
#include "kw/app.h"             /* new: kw/kw.h, kw/kw_err.h, kw/device.h, kw/fmt.h; kw/kw_module.h includes it */
#include "kw/drivers/serial.h"

static int hello_main(int argc, char **argv)
{
    const struct kw_device *con = kw_console_dev();

    if (con == NULL || kw_dev_get(con) != KW_OK)
        return 1;
    (void)kw_printf("%s: %d argument(s), up %lu ms\n", argv[0], argc - 1, (unsigned long)kw_uptime_ms());
    kw_dev_put(con);
    return 0;
}
KW_APP("hello", 1, hello_main, 1024, KW_PRIO_LOWEST / 2);
```

[T `app_hello.c`: 121 B in the firmware with record and text; 159 B as a module, five imports.] No `#if`, no POSIX name. A firmware lists
the file in `SOURCES`; `kw_add_module(hello FIRMWARE <image> SOURCES hello.c)` makes `hello.kwm`; with isolation on the loader fills the same
file with gates. A plain `main()` with `KIND app` stays the form of a portable POSIX program; it cannot be built in.

### 3.1 Entry, arguments, exit (`include/kw/app.h`, `kernel/kw_app.c`) [T `nat.h`, `kw_app.c`]

```c
/* The application of this source file: one per file, at file scope.
 *   name_        1..15 characters; it is argv[0]
 *   version_     0..65535, for the loader
 *   main_        int main_(int argc, char **argv); may be static
 *   stack_size_  of its thread: a multiple of 16, 256..65520; a thread that prints needs 320 bytes free
 *   prio_        a constant, 0 (highest) .. KW_CFG_PRIO_LEVELS - 1
 * Module build (KW_MODULE_BUILD): the record of the loader, as today; the loader gives the arguments.
 * Firmware build: thread object, stack and a const record of 24 bytes in section .kw_apps; argc is 1. */
#define KW_APP(name_, version_, main_, stack_size_, prio_)
/* Start every KW_APP() of the image, each in a thread of its own, any core. Returns how many, or the first error of
 * kw_thread_create() (those before it run). Once, from the first thread, after kw_dev_init(1). */
int kw_apps_start(void);
/* End the calling thread. In the main thread of an application it is "return code" from any depth; in another
 * thread of it only that thread ends. The caller holds no mutex that others wait for. Does not return. Thread. */
void kw_app_exit(int code);
/* Exit code of the built-in application `name`; KW_APP_RUNNING until it ends; KW_ENOENT: no such application.
 * Any context. (A loaded program: kw_mod_wait().) */
int32_t kw_app_result(const char *name);
#define KW_APP_RUNNING INT32_MAX
```

The image script gets `__kw_apps_start = .; KEEP(*(.kw_apps)) __kw_apps_end = .;`; an image that does not call `kw_apps_start()` links none of it.
- **Built in:** `kw_app_exit()` is the function of `kw_app.c`. Nothing is purged: the memory is the image's, the application cannot be killed.
- **Module, isolated or not:** `kw_app_exit` is an export line, no code: `KW_EXPORT_AS(module, kw_app_exit, kw_mod_exit)` (with POSIX in the
  image the target is `kw_posix_exit`; isolated: its gate). The loader's line for `exit` (thin-layers 3.5) goes: without POSIX no standard
  name is exported. The unload protocol (SH 16) takes back threads, timers, work items, callbacks, device references, open files and the
  block; none of that is POSIX code.
- Rule: the source releases what it took; the purge is the net for a kill or a fault. A program that must be killable at any moment locks
  with a `kw_sem_t` (D18): a kernel mutex of a killed thread keeps the module loaded.

### 3.2 `kw_dev_get()` / `kw_dev_put()` in the three forms

Built in: the plain pair counts. Module: `kw_dev_get_from(dev, __kwm_self)` counts and notes `{dev, module}`. **Isolated: get is a check
without a count, put is nothing:**

```text
# drivers/core/core.gates: replaces the deny of the pair, and entry 16:05 item 3
kw_dev_get_from  gate:kw  kw_user_dev_get  dev:any ptr   # r = kw_dev_get(dev); if (r == KW_OK) kw_dev_put(dev); return r;
kw_dev_put_from  ufn      kw_user_dev_put                # empty, unprivileged: no gate number
```

Safe because: (1) for `dev:` the dispatcher accepts only a device that a BUILT-IN driver serves (IP-2); that code is never unloaded, so a
reference has nothing to keep. (2) No count, no note: a program cannot fill `kw_dev_holds[8]` (`KW_ENOMEM` for every module), and a killed one
leaves nothing to purge. (3) `self` is not read. (4) The answer is that of `kw_dev_get()`: the source has one form. If isolated programs ever
reach devices of loadable drivers, the service becomes the counting one with the process as owner. The example of thin-layers section 1 runs
isolated as it stands. `kw_dev_state() _is_ready() _error()` stay `deny`: an application tests with `kw_dev_get()`.

### 3.3 The rest under isolation

**With the isolation package:** `kw_vfmt kw_vprint kw_vsnprintf kw_snprintf kw_err_text
kw_console_dev` and `libc` `pure`; the print functions `ufn` (`kw_vprint()` with a `put` that enters the gate; no lock in unprivileged code);
`kw_serial_write_text gate:kw kw_user_serial_write_text dev:serial rbuf:3 val` with the line lock around ONE write (32 characters stay
whole); class functions gates `dev:CLASS`; `kw_thread_sleep`, `_yield` gates; `kw_time_us`, `kw_uptime_ms` `ufn` over one gate with `out:2`
(a gate has no 64-bit result); `kw_fs_root` and the file calls by path gates that accept only the root.

**Not yet (O1):** calls on an object in the program's memory that the kernel links (threads, semaphores, mutexes, queues,
timers, `kw_file_t`, pools, heaps) stay `deny`: the kernel would follow pointers the program can write. Such a program is refused at load
(`KW_ENOSYM`); isolated it uses the POSIX handles that such an image has anyway.

## 4. The smallest useful image (Cortex-M3)

`KW_CFG_POSIX`, `_MODULES`, `_SHELL`, `_FS`, `_USERSPACE`, `_FMT_LL` all 0 (the defaults); components kernel, port, driver core, serial class
with one UART driver, `fmt`, `print`; no `EXPORTS`; one built-in application on the console.

| Part | Bytes | Source |
|---|---|---|
| kernel, port, start, fault, synchronisation, `memcpy memset strlen` | 6,862 | [M] `ref_m3` `smp_demo` 7,884 less its `main` and `kw_fw`, + 150 |
| driver core without modules | 1,010 | [E] dt-driver-model 7 |
| serial core, receive ring, UART driver, device objects | 1,230 | [E] bus-class 7 |
| `kw_vfmt kw_vprint kw_serial_write_text kw_serial_vprintf kw_printf`, line lock | 1,078 | [T] |
| `kw_apps_start()` and exit, `hello` with its record | 279 | [T] |
| **sum** (system timer and clock driver of the board not counted) | **about 10.5 KB** | |

RAM: kernel 1.6 KB, handler stack 2 KB [M]; per application 164 B + its stack; line mutex 32 B.
- **As a loadable program:** + module support 2,238 (modules-symbols 7) + driver core with modules 880 [E] + 8 B per exported name:
  `EXPORTS_FOR hello` (5 names) **about 13.3 KB**; `EXPORTS kernel ipc libc device serial text module` for programs not known yet: 17 to
  19 KB [E].
- **With POSIX for the same job:** about 2,400 B more (tier 1 [E thin-layers 11]) and a descriptor test per call.

## 5. Rules for samples, guides and tests

**Samples, guides.** (1) Every sample is native; `samples/native/hello.c` (section 3) is built three ways from the one file; POSIX samples
live in `samples/posix/` only. (2) The guide "Writing an application" is native from its first page; "Portable C with POSIX" is one chapter
of its own behind it and opens with the table of section 1. (3) `kwcheck.py sources --rule native-first`: no source below `samples/`
outside `samples/posix/` includes a header of `lib/posix/include`.

**Tests**, each with a negative control; Cortex-M3 first (QEMU `mps2-an385` until the simulator has the M3), then M0:

- **N1 image**, `KW_CFG_POSIX=0`: no defined symbol `kw_posix_* kw_px_* px_*` and none with a name of the POSIX list (`posix*.gates`:
  `printf write open exit __errno ...`): a deny list of `kwlint.py`.
- **N2 table, SDK:** `exports.json`, `kw_exports.c`, `exports.keys` have no group `posix` and none of those names (`strtol`, `memchr` are
  there); `sdk/include` has no file of `lib/posix/include`; a module that includes `<stdio.h>` does not compile, one that declares `printf`
  itself is refused by `pack`.
- **N3 module:** `hello.kwm` imports exactly `kw_console_dev kw_dev_get_from kw_dev_put_from kw_printf kw_uptime_ms` and runs.
- **N4 three forms:** built in, module, isolated (`emu_m0p`): the same console text; exit code 0 by `kw_app_result()` and `kw_mod_wait()`.
- **N5 one body:** image with POSIX: one `kw_vfmt`, one `kw_vprint`; `snprintf` and `kw_snprintf` have one address; POSIX stdio <= 110 B.
- **N6 budgets** (`tests/emu/paths`): bytes of the rows of section 0 (+5 %); `kw_printf("%d\n", 12345)`: at most 560 instructions above the
  serial write, 2 writes, 260 B of stack; `kw_snprintf("%d")` at most 380; the lock pair of a print call (not measured yet) by its first value.
- **N7 host:** `kw_vsnprintf()` against the host's `snprintf()`; `kw_serial_write_text()` with LF first, last, double, none, and a failing
  write [T `bench.c`, on the M3]; two threads with lines of 100 characters never mix; a handler never blocks.
- **N8 end**, `KW_CFG_POSIX=0`: a program killed with a device reference, an open file and a running timer: all three are gone afterwards.

## 6. Open

- **O1.** Isolated native programs with kernel objects of their own (3.3). A way: the address of the program's object is only a key to an
  object in a firmware pool (about 200 B per family [E]); `kw_thread_create()` has eight parameters, a gate four. Not designed.
- **O2.** `KW_MS()` compiles the tick rate into a module: `KW_CFG_TICK_HZ` must be under the keys (to check in modules-symbols 3.5), else
  a module built for another rate sleeps wrongly.
- **O3.** The format attribute refuses `"%u"` with a `uint32_t` on Arm; without it a wrong argument is found on the chip.
