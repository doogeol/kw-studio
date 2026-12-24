# A very light POSIX-like layer for user-executable modules (kw-rtos)

Phase "Research", topic `posix-minimal`. Written 2026-12-23 against repository baseline `b9f68d3`
(branch `feature/kw-rtos-restructure`). Nothing in the repository was changed.

- Probe code and raw outputs of every measurement: `research/posix-minimal-probe/`
  (`types_probe.c`, `decl_probe.c`, `tcb_layout.c`, `member_sizes.py`, `libc_cost/`, `proto/`, `sdk/`, `pdftext.py`, outputs in
  the `out/` directories).
  The probe code was compiled, never executed. It is not a design to copy: it exists to put numbers on the options.
- Sibling notes used and not repeated here: `research/linux-driver-model.md` (driver and device structures, file
  operations), `research/zephyr-structure.md` (LLEXT, symbol tables by hash), `understand/modules.md` (present loader,
  import mechanics), `understand/footprint.md` (measured sizes of the present tree), `design/FRAME.md` section 7.

## 0. Tags

| Tag | Meaning |
|---|---|
| **[V Sn]** | Read this session in the fetched web source Sn (section 1.1). The fetch tool returns an extraction of the page made by a small model, not the raw bytes; every number was asked for explicitly, and where a second source exists it is named. |
| **[L]** | Read this session in a local file: the installed toolchain (Arm GNU Toolchain 13.3.Rel1, newlib 4.4.0) or the repository. Verified, not from the web. |
| **[P]** | Measured this session by compiling probe code with `arm-none-eabi-gcc 13.3.1`, `-Os`, for `-mcpu=cortex-m0` and `-mcpu=cortex-m3`. |
| **[E]** | Estimate derived from [P] / [L] numbers; the method is stated. |
| **[M]** | From memory. Not confirmed in a source this session. |
| **[D]** | Design proposal of these notes. |
| **[N file]** | Taken from another notes file of this project (`understand/...`, `research/...`), where its own verification status is recorded. Not re-verified here. |

---

## 1. Sources actually fetched

### 1.1 Web (all fetched 2026-12-23)

| Id | Document | URL |
|---|---|---|
| S1 | POSIX.1-2017 (The Open Group Base Specifications Issue 7, 2018 edition, IEEE Std 1003.1-2017), `open` | `https://pubs.opengroup.org/onlinepubs/9699919799/functions/open.html` |
| S2 | same, `read` | `.../functions/read.html` |
| S3 | same, `ioctl` | `.../functions/ioctl.html` |
| S4 | same, `<fcntl.h>` | `.../basedefs/fcntl.h.html` |
| S5 | same, `<errno.h>` | `.../basedefs/errno.h.html` |
| S6 | same, `<unistd.h>` | `.../basedefs/unistd.h.html` |
| S7 | same, `<limits.h>` | `.../basedefs/limits.h.html` |
| S8 | same, `<pthread.h>`, `pthread_create` | `.../basedefs/pthread.h.html`, `.../functions/pthread_create.html` |
| S9 | same, `<semaphore.h>` | `.../basedefs/semaphore.h.html` |
| S10 | same, `exit`, `_exit` | `.../functions/exit.html`, `.../functions/_exit.html` |
| S11 | same, `clock_getres` (with `clock_gettime`), `nanosleep` | `.../functions/clock_getres.html`, `.../functions/nanosleep.html` |
| S12 | same, System Interfaces chapter 2 "General Information" (2.3, 2.5, 2.8.5, 2.9.1-2.9.5, 2.12, 2.14; read in three chunks) | `.../functions/V2_chap02.html` |
| S13 | same, Rationale Appendix E "Subprofiling Considerations" | `.../xrat/V4_subprofiles.html` |
| S14 | POSIX.1-2001/2004 (Issue 6), `usleep` | `https://pubs.opengroup.org/onlinepubs/009695399/functions/usleep.html` |
| S15 | POSIX.1-2024 (Issue 8), `posix_devctl`, `read`; `ioctl` page requested: HTTP 404 | `https://pubs.opengroup.org/onlinepubs/9799919799/functions/posix_devctl.html`, `.../functions/read.html`, `.../functions/ioctl.html` |
| Z1 | Zephyr documentation (latest), POSIX: overview | `https://docs.zephyrproject.org/latest/services/portability/posix/overview/index.html` |
| Z2 | same, Application Environment Profiles (PSE51/52/53) | `.../posix/aep/index.html` |
| Z3 | same, option groups | `.../posix/option_groups/index.html` |
| Z4 | same, implementation, conformance, additional options | `.../posix/implementation/index.html`, `.../posix/conformance/index.html`, `.../posix/kconfig/index.html` |
| Z5 | Zephyr documentation, user mode: system calls, overview | `https://docs.zephyrproject.org/latest/kernel/usermode/syscalls.html`, `.../kernel/usermode/overview.html` |
| Z6 | Zephyr documentation, LLEXT index, configuration, loading | `https://docs.zephyrproject.org/latest/services/llext/index.html`, `.../config.html`, `.../load.html` |
| Z7 | Zephyr source `main`: `include/zephyr/sys/fdtable.h` | `https://raw.githubusercontent.com/zephyrproject-rtos/zephyr/main/include/zephyr/sys/fdtable.h` |
| Z8 | Zephyr source: `lib/os/zvfs/zvfs_fdtable.c` | `.../main/lib/os/zvfs/zvfs_fdtable.c` |
| Z9 | Zephyr source: `include/zephyr/posix/fcntl.h`, `lib/libc/minimal/include/errno.h`, `lib/libc/minimal/include/stdio.h` | `.../main/include/zephyr/posix/fcntl.h` etc. |
| Z10 | Zephyr source: `subsys/portability/posix/options/mutex.c` | `.../main/subsys/portability/posix/options/mutex.c` |
| Z11 | Zephyr source: `lib/libc/newlib/libc-hooks.c` | `.../main/lib/libc/newlib/libc-hooks.c` |
| N1 | newlib manual "The Red Hat newlib C Library", chapters "System Calls" and "Reentrancy" (offsets 0 and 440000 of the page) | `https://sourceware.org/newlib/libc.html` |
| N2 | newlib `README` (configure options), read from the Cygwin mirror | `https://raw.githubusercontent.com/cygwin/cygwin/main/newlib/README` |
| C1 | picolibc `doc/os.md` | `https://raw.githubusercontent.com/picolibc/picolibc/main/doc/os.md` |
| C2 | picolibc `doc/tls.md`, `doc/locking.md` | `.../main/doc/tls.md`, `.../main/doc/locking.md` |
| C3 | picolibc `doc/printf.md` | `.../main/doc/printf.md` |
| C4 | picolibc `libc/include/sys/errno.h`, `sys/_default_fcntl.h`, `sys/_fcntl_flags.h` | `https://raw.githubusercontent.com/picolibc/picolibc/main/libc/include/sys/...` |
| X1 | NuttX documentation 12.5.1, character device drivers | `https://nuttx.apache.org/docs/12.5.1/components/drivers/character/index.html` |
| X2 | NuttX documentation 12.8.0: file system, special files and device numbers | `https://nuttx.apache.org/docs/12.8.0/components/filesystem/index.html`, `.../special_files_dev_num.html` |
| X3 | NuttX documentation 12.8.0: syscall layer | `https://nuttx.apache.org/docs/12.8.0/components/syscall.html` |
| X4 | NuttX documentation 12.8.0: Linux processes vs NuttX tasks; device drivers | `https://nuttx.apache.org/docs/12.8.0/implementation/processes_vs_tasks.html`, `.../device_drivers.html` |
| X5 | NuttX source `master`: `include/nuttx/fs/fs.h`, `include/nuttx/fs/ioctl.h` | `https://raw.githubusercontent.com/apache/nuttx/master/include/nuttx/fs/fs.h`, `.../ioctl.h` |
| F1 | FreeRTOS+POSIX repository: `README.md`, repository page (licence), `FreeRTOS-Plus-POSIX/include/FreeRTOS_POSIX_internal.h`, `.../include/portable/FreeRTOS_POSIX_portable_default.h` | `https://github.com/FreeRTOS/Lab-Project-FreeRTOS-POSIX` and `raw.githubusercontent.com/FreeRTOS/Lab-Project-FreeRTOS-POSIX/main/...` |
| R1 | RT-Thread programming manual: file system (DFS), I/O device model, POSIX (first 100000 characters) | `https://www.rt-thread.io/document/site/programming-manual/filesystem/filesystem/`, `.../device/device/`, `.../posix/posix/` |
| R2 | RT-Thread source `master`: `components/dfs/dfs_v1/include/dfs_file.h` | `https://raw.githubusercontent.com/RT-Thread/rt-thread/master/components/dfs/dfs_v1/include/dfs_file.h` |
| K1 | Linux kernel documentation "Decoding an IOCTL Magic Number" (bit layout only; nothing copied) | `https://docs.kernel.org/userspace-api/ioctl/ioctl-decoding.html` |
| A1 | Arm "Cortex-M4 Devices Generic User Guide", ARM DUI 0553B (ID012616). PDF delivered by the fetch tool; its text was extracted locally and read directly (sections 2.1.1, 2.1.3 Table 2-10, 2.3.2 Table 2-16, 2.3.7 Figure 2-3 and Table 2-17, 3.12.10, 4.5) | `https://documentation-service.arm.com/static/5f2ac76d60a93e65927bbdc5` |
| RV1 | RISC-V Instruction Set Manual, Volume II (Privileged), version 20260120, "Machine-Level ISA" (two chunks) | `https://docs.riscv.org/reference/isa/v20260120/priv/machine.html` |

### 1.2 Local sources

| Id | What | Where |
|---|---|---|
| T1 | newlib 4.4.0 headers of Arm GNU Toolchain 13.3.Rel1 (`_newlib_version.h`: `_NEWLIB_VERSION "4.4.0"`) | `/Applications/ArmGNUToolchain/13.3.rel1/arm-none-eabi/arm-none-eabi/include/` (`sys/errno.h`, `sys/_default_fcntl.h`, `sys/unistd.h`, `time.h`, `sys/features.h`, `sys/_pthreadtypes.h`, `sys/stat.h`, `sys/syslimits.h`, `sys/dirent.h`, `devctl.h`, `newlib.h`, `newlib-nano/newlib.h`) |
| T2 | newlib / newlib-nano archives and spec files of the same toolchain | `.../arm-none-eabi/lib/thumb/v6-m/nofp/`, `.../thumb/v7-m/nofp/` (`libc.a`, `libc_nano.a`), `.../lib/nano.specs`, `nosys.specs` |
| T3 | littlefs v2.11.3 header in the repository | `kw-rtos/third_party/littlefs/lfs.h` |
| T4 | Repository sources and headers | `kw-rtos/include/kw/*.h`, `kw-rtos/mod/kw_module.c`, `kw-rtos/fs/kw_fs.c`, `kw-rtos/kernel/kw_heap.c`, `kw-rtos/kernel/kw_sync.c`, `kw-rtos/kernel/kw_internal.h`, `kw-rtos/shell/kw_shell.c`, `kw-rtos/Makefile` |

### 1.3 Not reachable, and what was used instead

| Wanted | Result | Used instead |
|---|---|---|
| IEEE Std 1003.13-2003 (PSE51 profile text) | not public; not attempted | Zephyr's profile page Z2 and the POSIX.1-2017 option groups S13, which the standard says are modelled on the units of functionality of IEEE Std 1003.13-1998 |
| newlib sources at `sourceware.org` (git and cgit, raw files) | access-denied page | the installed 4.4.0 headers T1 (so all newlib numbers below are for 4.4.0, not for upstream master) and the Cygwin mirror for the README |
| `nuttx.apache.org/docs/latest/...` | empty page bodies | the versioned pages 12.5.1 / 12.8.0 and the source headers |
| Arm `developer.arm.com` HTML pages (Cortex-M3 / M0 user guides, the "how to write an SVC function" article) | redirect to a page without body text | the Cortex-M4 guide PDF A1 (same exception model for ARMv7-M; ARMv6-M specifics are [M]) |
| `freertos.org` FreeRTOS+POSIX page | truncated | the repository files F1 |
| Zephyr `kernel/errno.c` | HTTP 404 at the guessed paths | Z11 (which shows that `__errno()` returns `z_errno()`) |

---

## 2. Findings

### 2.1 What POSIX fixes and what it leaves to the implementation

| Topic | Fact | Source |
|---|---|---|
| Open flags, `fcntl` commands | Names only. Command values must be unique, creation flags bitwise distinct, all usable in `#if`. **No numeric values.** | [V S4] |
| errno values | Names only; distinct positive values; `EAGAIN`/`EWOULDBLOCK` may be equal, `ENOTSUP`/`EOPNOTSUPP` may be equal. ISO C requires only `EDOM`, `EILSEQ`, `ERANGE`. | [V S5] |
| `errno` object | A modifiable lvalue of type `int`; macro or external identifier is unspecified. Per thread: one thread's value is not affected by other threads. No function sets it to 0; examine it only when the return value says so. | [V S5], [V S12 2.3] |
| Standard descriptors | `STDIN_FILENO` 0, `STDOUT_FILENO` 1, `STDERR_FILENO` 2 are the only numeric values in `<unistd.h>` that matter here. `SEEK_*`, `F_OK`... have no prescribed values. | [V S6] |
| Descriptor allocation | Every call that opens a descriptor allocates, atomically, the lowest number not open in the process. | [V S12 2.14] |
| `open` | Creates an "open file description" and a descriptor referring to it. Exactly one access mode (`O_RDONLY`, `O_WRONLY`, `O_RDWR`, ...). With `O_NONBLOCK` on a device, `open` does not wait for the device to become ready. Returns -1 and sets errno on failure. Errors of interest: `EMFILE` (no descriptor left in the process), `ENFILE` (system table full), `ENOENT`, `ENXIO` (device does not exist), `EEXIST`, `EISDIR`, `ENAMETOOLONG`, `ENOSPC`, `EROFS`, `EINVAL` (may fail: bad `oflag`). | [V S1] |
| `read` | Returns the number of bytes read, never more than asked; 0 at end of file; short counts are allowed. With `O_NONBLOCK` and no data: -1 and `EAGAIN`; without: blocks until some data is there. The offset advances only for seekable files. | [V S2] |
| `ioctl` | In POSIX.1-2017 it exists only for STREAMS (`<stropts.h>`), is marked obsolescent, and "may be removed". Prototype `int ioctl(int, int, ...)`. Driver errors listed: `EINVAL`, `EIO`, `ENOTTY`, `ENXIO`, `ENODEV`. | [V S3] |
| `ioctl` in POSIX.1-2024 | No `ioctl` page (HTTP 404 on the Issue 8 site, whose `read` page exists). New: `int posix_devctl(int fildes, int dcmd, void *dev_data_ptr, size_t nbyte, int *dev_info_ptr)` in `<devctl.h>` (option DC), first released in Issue 8, derived from POSIX.26; returns 0 or an error number (not -1/errno); its rationale: the third `ioctl` argument varies in size and type with the command, so an explicit size was added. | [V S15] |
| `usleep` | Obsolescent in Issue 6 (argument below 1,000,000; use `nanosleep`). Not declared in `<unistd.h>` of POSIX.1-2017. | [V S14], [V S6] |
| `sleep`, `_exit`, `read`, `write`, `close`, `lseek`, `isatty`, `unlink`, `rmdir`, `dup`, `dup2`, `access`, `getpid` | Declared in `<unistd.h>`; `fsync` under the File Synchronization option. | [V S6] |
| Clocks | `CLOCK_REALTIME` is mandatory; `CLOCK_MONOTONIC` only with the Monotonic Clock option; it counts from an unspecified point that does not change after start-up and cannot be set. `clock_gettime` returns 0 / -1+errno (`EINVAL` unknown clock, `EOVERFLOW`). | [V S11], [V S12 2.8.5] |
| `nanosleep` | Suspends the calling thread; the time is rounded up to the sleep resolution; measured on `CLOCK_REALTIME`; `EINVAL` when `tv_nsec` is negative or at least 1,000 million; `EINTR` on a signal. | [V S11] |
| Threads | `pthread_*` functions return an error number (they do not use errno) and never return `EINTR`. Returning from a thread's start routine equals `pthread_exit(value)`. Returning from `main` equals `exit(value)`. `attr == NULL` means default attributes. | [V S8] |
| Thread types | `pthread_t`, `pthread_mutex_t`, `pthread_cond_t`, `pthread_attr_t`... are described in `<sys/types.h>`; no layout is prescribed. Static initializers required: `PTHREAD_MUTEX_INITIALIZER`, `PTHREAD_COND_INITIALIZER`, `PTHREAD_RWLOCK_INITIALIZER`. About 100 functions in `<pthread.h>`. | [V S8] |
| Semaphores | `sem_t`; `sem_init(sem_t *, int, unsigned)`, `sem_wait`, `sem_trywait`, `sem_timedwait`, `sem_post`, `sem_getvalue`, `sem_destroy`, plus the named-semaphore calls. Part of the base since Issue 7. | [V S9] |
| Mandatory in Issue 7 | `_POSIX_THREADS`, `_POSIX_TIMERS`, `_POSIX_SEMAPHORES` are always 200809L; `_POSIX_MONOTONIC_CLOCK` is optional. | [V S6] |
| `exit` | Runs `atexit` functions in reverse order, flushes and closes all streams, then terminates as `_exit`. `_exit`/`_Exit`: no `atexit` functions, streams are not flushed; all descriptors of the process are closed; threads do not run cleanup handlers. | [V S10] |
| Thread safety | All functions are thread-safe except a list that includes `strtok`, `rand`, `strerror`, `getenv`, `readdir`, `localtime`, `gmtime`, `asctime`, `ctime`. | [V S12 2.9.1] |
| Minimum limits | `_POSIX_OPEN_MAX` 20, `_POSIX_PATH_MAX` 256, `_POSIX_NAME_MAX` 14, `_POSIX_THREAD_THREADS_MAX` 64, `_POSIX_SEM_NSEMS_MAX` 256, `_POSIX_SEM_VALUE_MAX` 32767, `ATEXIT_MAX` at least 32, `_POSIX_STREAM_MAX` 8, `_POSIX_THREAD_KEYS_MAX` 128. | [V S7] |

Consequences for kw-rtos: a table of 8 descriptors, 4 `atexit` slots and so on is **below** the POSIX minimums. The layer
is "POSIX-like", never "POSIX conformant", and the documentation should say so. All numeric constants are a free choice of
the implementation; the only reason to pick particular numbers is agreement with the C library headers a module is compiled
against (2.4).

### 2.2 PSE51 and the POSIX option groups

IEEE 1003.13 itself was not read (1.3). What the two readable sources say:

- POSIX.1-2017 Appendix E defines "subprofiling option groups" modelled on the units of functionality of IEEE Std
  1003.13-1998, so that profiles can subset the interfaces [V S13]. Zephyr states that IEEE 1003.13-2003 is inactive and
  that its intent lives on in these options and option groups [V Z1, Z2].
- PSE51 (Minimal Realtime System Profile) as Zephyr tabulates it [V Z2]:

| Kind | Members |
|---|---|
| Base | the POSIX system interfaces: threads, timers, semaphores, barriers, spin locks, reader-writer locks, clock selection, time-outs... [V Z4 conformance table] |
| Option groups | `POSIX_C_LANG_JUMP`, `POSIX_C_LANG_SUPPORT`, `POSIX_DEVICE_IO`, `POSIX_SIGNALS`, `POSIX_SINGLE_PROCESS`, `XSI_THREADS_EXT` |
| Options | `_POSIX_FSYNC`, `_POSIX_MEMLOCK`, `_POSIX_MEMLOCK_RANGE`, `_POSIX_MONOTONIC_CLOCK`, `_POSIX_SHARED_MEMORY_OBJECTS`, `_POSIX_SYNCHRONIZED_IO`, `_POSIX_THREAD_ATTR_STACKADDR`, `_POSIX_THREAD_ATTR_STACKSIZE`, `_POSIX_THREAD_CPUTIME`, `_POSIX_THREAD_PRIO_INHERIT`, `_POSIX_THREAD_PRIO_PROTECT`, `_POSIX_THREAD_PRIORITY_SCHEDULING`, `_POSIX_THREAD_SPORADIC_SERVER` |
| Added by PSE52 | `POSIX_C_LANG_MATH`, `POSIX_FD_MGMT`, `POSIX_FILE_SYSTEM`, message passing, tracing |
| Added by PSE53 | `POSIX_MULTI_PROCESS`, `POSIX_NETWORKING`, `POSIX_PIPE`, `POSIX_SIGNAL_JUMP`, ... |

So PSE51 has **no file system and no `lseek`**: those are PSE52 (`POSIX_FILE_SYSTEM`, `POSIX_FD_MGMT`).

Function lists of the groups that matter (identifier lists from [V S13]; the same lists appear in [V Z3]):

| Group | Functions |
|---|---|
| `POSIX_DEVICE_IO` (49 identifiers) | `open close read write pread pwrite poll select pselect FD_CLR FD_ISSET FD_SET FD_ZERO`; streams: `fopen fdopen freopen fclose fflush fileno clearerr feof ferror setbuf setvbuf`; `fgetc fgets getc getchar gets ungetc fread fscanf scanf vfscanf vscanf`; `fputc fputs putc putchar puts fwrite fprintf printf vfprintf vprintf perror`; `stdin stdout stderr` |
| `POSIX_FD_MGMT` | `dup dup2 fcntl fgetpos fseek fseeko fsetpos ftell ftello ftruncate lseek rewind` |
| `POSIX_FILE_SYSTEM` [V Z3] | `access chdir closedir creat fchdir fpathconf fstat fstatvfs getcwd link mkdir mkstemp opendir pathconf readdir remove rename rewinddir rmdir stat statvfs tmpfile tmpnam truncate unlink utime` |
| `POSIX_SINGLE_PROCESS` | `confstr environ errno getenv setenv sysconf uname unsetenv` |
| `POSIX_TIMERS` | `clock_getres clock_gettime clock_settime nanosleep timer_create timer_delete timer_getoverrun timer_gettime timer_settime` |
| `POSIX_C_LANG_SUPPORT` (about 115 identifiers) | contains `memcpy memset memmove memcmp strlen strcmp strncmp strcpy strncpy strchr strrchr strtol strtoul atoi malloc free calloc realloc abs qsort bsearch snprintf sprintf sscanf vsnprintf time rand srand`; **not** in it: `printf` (device I/O), `abort` (signals), `exit`/`atexit`/`sleep`/`_exit` (multi-process), `getenv` (single process) |
| `POSIX_THREADS_BASE` [V Z3] | 49 functions: create/join/detach/exit/self/equal/once, attributes, mutex, condition variable, keys, cancellation, barriers, `sched_yield` |
| `POSIX_SEMAPHORES` [V Z3] | `sem_close sem_destroy sem_getvalue sem_init sem_open sem_post sem_trywait sem_unlink sem_wait` |
| `POSIX_MULTI_PROCESS` [V Z3] | `_Exit _exit assert atexit clock exec* exit fork getpgrp getpgid getpid getppid getsid setsid sleep times wait waitid waitpid` |

What Zephyr's own table marks as supported out of these groups: in `POSIX_FD_MGMT` only `ftruncate`; in
`POSIX_FILE_SYSTEM` 10 of 26 (`closedir fstat mkdir opendir readdir remove rename rmdir stat unlink`); several signal
functions exist only to fail with `ENOSYS` [V Z3, table cells as extracted; the other cells are empty]. Even a large
project picks a small core.

### 2.3 newlib 4.4.0 as installed (the only C library on the build machine)

#### 2.3.1 Operating-system interface

- The manual lists the routines a port must supply, and says that do-nothing stubs are enough to link: `_exit`, `close`,
  `environ`, `execve`, `fork`, `fstat`, `getpid`, `isatty`, `kill`, `link`, `lseek`, `open`, `read`, `sbrk`, `stat`,
  `times`, `unlink`, `wait`, `write` [V N1]. The library calls them through reentrant covers `_open_r`, `_close_r`,
  `_read_r`, `_write_r`, `_lseek_r`, `_fstat_r`, `_sbrk_r`, `_kill_r`, `_getpid_r`, `_stat_r`, `_times_r`, `_unlink_r`,
  `_link_r`, `_fork_r`, `_execve_r`, `_wait_r`, which take a `struct _reent *` [V N1].
- Reentrancy: every function that has global state exists in a `_r` form taking a `struct _reent *`; the plain form uses
  the global `_impure_ptr`. A multi-threaded system either calls the `_r` forms with a per-thread structure or points
  `_impure_ptr` at the running thread's structure. There are two sizes of `struct _reent`, chosen by `_REENT_SMALL` [V N1].
- Object code of the installed `libc_nano.a` (v7-M), disassembled [L T2]:
  - `__errno()` returns the value of `_impure_ptr` (the errno member is at offset 0 of `struct _reent`);
  - `_write_r` clears a **plain global `int errno`**, calls `_write`, and if the result is -1 and that global is non-zero
    copies it into the `struct _reent` it was given. Stubs written for newlib therefore have to set the global `errno`
    (the `#undef errno` / `extern int errno;` idiom), not `*__errno()`;
  - `strtol` reports range errors through a call to `__errno()`.
- `errno` in the headers: `#define errno (*__errno())`, unless the library was configured with thread-local reentrancy
  (`_REENT_THREAD_LOCAL`), which neither installed variant is [L T1 `sys/errno.h`, `newlib.h`, `newlib-nano/newlib.h`].
- Both installed variants are built with `_RETARGETABLE_LOCKING`; the nano variant additionally with `_NANO_FORMATTED_IO`,
  `_NANO_MALLOC`, `_LITE_EXIT`, `_WANT_REENT_SMALL`, and without `_WANT_IO_LONG_LONG` and `_WANT_IO_C99_FORMATS`
  [L T1]. README descriptions of these options: nano malloc is for systems with very little memory; nano formatted I/O
  moves floating point into weak functions that are linked only on request (`-u _printf_float`); lite exit does not run
  clean-up functions [V N2].
- `nano.specs` adds `-isystem =/include/newlib-nano` and replaces `-lc` by `-lc_nano` [L T2].
- Zephyr's newlib glue shows the usual pattern for an RTOS: `_read`/`_write` forward to console hooks, `_open`/`_close`
  return -1, `_lseek` returns 0, `_isatty` is true for 0..2, `_fstat` reports a character device, `_getpid` returns 0,
  `_exit` loops, `_sbrk` moves a break inside a fixed arena, `__errno` (weak) returns the kernel's per-thread errno
  location, and the `__retarget_lock_*` functions map to kernel mutexes and semaphores [V Z11].

#### 2.3.2 What the bare-metal headers do and do not give a module [P `types_probe.c`, `decl_probe.c`, `sdk/`]

| Item | Result (arm-none-eabi, newlib 4.4.0, Cortex-M0 and M3 identical) |
|---|---|
| `-std=gnu11` | `open close read write lseek fstat stat isatty unlink fsync fcntl usleep sleep getpid _exit strdup strnlen dprintf fileno` are declared. `clock_gettime`, `nanosleep`, all `pthread_*` functions and `sched_yield` are **not** declared (implicit-declaration warnings). |
| `-std=c11` (the project's flag) | strict ISO mode: `__POSIX_VISIBLE` is 0; additionally `usleep`, `strdup`, `strnlen`, `dprintf`, `fileno` and the types `pthread_t`, `pthread_mutex_t`, `pthread_cond_t` disappear. `-D_DEFAULT_SOURCE` or `-std=gnu11` brings them back; `-D_POSIX_C_SOURCE=200809L` brings back everything except `usleep`. |
| `-D_POSIX_TIMERS=1 -D_POSIX_MONOTONIC_CLOCK=200809L` | `clock_gettime`, `nanosleep` are declared and `CLOCK_MONOTONIC` is defined. Without the second macro `CLOCK_MONOTONIC` does not exist. (`sys/features.h` defines these macros only for RTEMS, Cygwin and XMK.) |
| `-D_POSIX_THREADS=1` | the `pthread_*` functions and `sched_yield` are declared. |
| Headers that do not exist | `semaphore.h`, `sys/ioctl.h`, `poll.h`, `sys/poll.h`, `mqueue.h`, `sys/mman.h`, `sys/statvfs.h`, `sys/termios.h`. `dirent.h` exists but includes `sys/dirent.h`, which is only `#error "<dirent.h> not supported"`. |
| Shadowing | A directory given with `-isystem` is searched before the toolchain's own directories, so an SDK directory can add `semaphore.h`, `sys/ioctl.h` and replace `sys/dirent.h` or `sys/_pthreadtypes.h` (both tried). |
| Whole example | A 60-line module (`sdk/demo_app.c`: `open` of `/dev/uart0` with `O_NONBLOCK`, `ioctl`, `read`, `open`/`write`/`lseek`/`close` of a file, `clock_gettime`, a pthread with a statically initialised mutex, a semaphore, `printf`, `puts`) compiles without a warning against the unmodified newlib headers plus two SDK headers (`semaphore.h`, `sys/ioctl.h`) and the four `-D` options above; with `-std=gnu11`, `-std=c11 -D_DEFAULT_SOURCE` and `-ffreestanding`. Object: 312 bytes of code + 72 bytes of strings. Its undefined symbols are exactly: `__errno clock_gettime close ioctl lseek open printf pthread_create pthread_join pthread_mutex_lock pthread_mutex_unlock puts read sem_init sem_post sem_wait usleep write`. |

Hidden references that newlib's headers or the compiler put into a module [P `sdk/out/t_macros.c`, `t_builtin.c`]:

| Source text | Reference in the object | Note |
|---|---|---|
| `getchar()`, `putchar(c)`, `puts(s)`, `printf`, `snprintf`, `atoi`, `malloc` | the function of the same name | no macro tricks in this newlib |
| `fprintf(stderr, ...)`, `stdout`, `stdin` | `fprintf` **and the data symbol `_impure_ptr`** | `stderr` is a member of the reentrancy structure |
| `isdigit(c)`, `toupper(c)` ... | **data symbol `_ctype_`** (257-byte table in `libc_nano.a`) | |
| `assert(x)` | `__assert_func` plus file name, function name and expression text in the module | |
| `printf("hello\n")`, `printf("%s\n", s)`, `printf("x")`, `fprintf(stdout, "hi")` without `-ffreestanding` | `puts`, `puts`, `putchar`, `fputs` + `_impure_ptr` | compiler built-in rewriting; `-ffreestanding` or `-fno-builtin-printf` stops it (the latter not for `fprintf`) |
| struct copy / struct clear | `memcpy`, `memset` | [N `understand/modules.md` experiment 12] |
| 64-bit division, and on Cortex-M0 also 32-bit division, 64-bit multiply, dense `switch` | `__aeabi_uldivmod`, `__aeabi_uidiv`, `__aeabi_lmul`, `__gnu_thumb1_case_*` | [N `understand/modules.md` 3.4] |

#### 2.3.3 What newlib costs when a module links it itself [P `libc_cost/run.sh`, flags `-Os -ffunction-sections --gc-sections`, stubs forwarding to firmware imports]

| Module uses (and nothing else) | newlib-nano, M0: text / data / bss | newlib-nano, M3 | full newlib, M0 | full newlib, M3 |
|---|---|---|---|---|
| `puts("hello")` | 2,512 / 92 / 332 | 2,364 / 92 / 332 | 7,584 / 1,376 / 380 | 6,788 / 1,376 / 380 |
| `printf("hello %d %s %x\n", ...)` | 4,152 / 92 / 332 | 3,748 / 92 / 332 | 36,700 / 1,744 / 380 | 28,272 / 1,744 / 380 |
| `snprintf` into a stack buffer + `write` | 2,796 / 80 / 16 | 2,520 / 80 / 16 | 36,716 / 1,744 / 380 | 28,352 / 1,744 / 380 |
| `getchar()` | 2,412 / 92 / 332 | 2,264 / 92 / 332 | 5,048 / 1,384 / 380 | 4,520 / 1,384 / 380 |
| `fopen` + `fread` + `fclose` | 3,872 / 92 / 332 | 3,400 / 92 / 332 | 7,016 / 1,376 / 380 | 6,492 / 1,376 / 380 |
| `malloc` + `free` | 616 / 80 / 16 | 588 / 80 / 16 | 2,592 / 1,368 / 372 | 2,240 / 1,368 / 372 |
| `strtol` | 872 / 80 / 0 | 552 / 80 / 0 | 940 / 328 / 312 | 628 / 328 / 312 |
| `exit(n)` | 56 / 0 / 4 | 52 / 0 / 4 | 536 / 4 / 412 | 444 / 4 / 412 |
| `memset memcpy memmove strlen strcmp strncmp memcmp strchr` (all eight, plus the caller) | 324 / 0 / 4 | 368 / 0 / 4 | 1,224 / 0 / 4 | 1,764 / 0 / 4 |

The 80 bytes of data are the small reentrancy structure (`_impure_data` is 76 bytes + the pointer); the 332 bytes of bss
are the three `FILE` objects and stdio bookkeeping. Every one of these costs is paid **per module**.

Selected `libc_nano.a` member sizes, bytes of code [P `member_sizes.py`]:

| Function | v6-M | v7-M | | Member (v7-M) | Bytes |
|---|---|---|---|---|---|
| `memset` | 16 | 16 | | `nano-vfprintf_i.o` (integer conversion) | 834 |
| `memcpy` (`memcpy-stub.o`) | - | 28 | | `nano-vfprintf.o` | 701 |
| `memmove` | 36 | 52 | | `nano-svfprintf.o` (string target) | 953 |
| `memcmp` | 28 | 32 | | `nano-vfprintf_float.o` | 1,446 |
| `strlen` | 14 | 64 | | `nano-vfscanf.o` + `_i.o` | 934 + 703 |
| `strcmp` | 20 | 28 | | `mallocr.o` (nano malloc) | 324 |
| `strncmp` | 34 | 36 | | `findfp.o` (stdio set-up) | 596 + 316 bss |
| `strcpy` | 16 | 16 | | `fvwrite.o` | 664 |
| `strncpy` | 40 | 38 | | `fflush.o` | 376 |
| `strchr` | 28 | 26 | | `qsort.o` | 774 |
| `strrchr` | 40 | 44 | | `getopt.o` | 1,744 |
| `strtol` | 332 | 288 | | `strerror.o` | 2,699 |
| `strtoul` | 316 | 264 | | `setjmp.o` | 104 |
| `atoi` | 24 | 16 | | `ctype_.o` (table) | 257 |

### 2.4 picolibc (not installed; documentation and headers only)

| Topic | Fact | Source |
|---|---|---|
| stdio | No file descriptors needed for the console: the application defines `stdin`, `stdout`, `stderr` as pointers to `FILE` objects that carry a put-character and a get-character function (`FDEV_SETUP_STREAM`). | [V C1] |
| What it needs from the system | `_exit`; `sbrk` for malloc (or a built-in heap between linker symbols); `open close read write lseek` only for `fopen`/`fdopen`; `write` only for `dprintf`; `gettimeofday`, `times` for the time functions. | [V C1] |
| errno and other library state | Thread-local storage of the toolchain (`-ftls-model=local-exec`), not a reentrancy structure. A thread needs its own TLS block: allocate `__tls_size` bytes, copy `__tdata_size` bytes from `__tdata_source`, clear the rest, set the thread pointer (`_set_tls`, `_init_tls`). | [V C2] |
| Locking | `__retarget_lock_*` functions and one global recursive lock; stubs that do nothing by default. | [V C2] |
| printf variants | Selected by `--printf=` with one letter: `d`, `f`, `l`, `i`, `m` (double, float, long long, integer, minimal). Sizes of one example program on ARMv7-M, text bytes: 7,544 / 6,856 / 2,100 / 1,924 / 1,420; data 80 and bss 4,104 in all cases. | [V C3] |
| errno numbers | The same as newlib's for every value checked (table in 2.5.1). | [V C4] |
| **Open flag numbers** | **Not the same as newlib 4.4.0**: `_FAPPEND` 0x0400, `_FCREAT` 0x0040, `_FTRUNC` 0x0200 (newlib: 0x0008, 0x0200, 0x0400). `_FEXCL` 0x0800, `_FSYNC` 0x2000, `_FNONBLOCK` 0x4000, `_FNOCTTY` 0x8000 are equal. Zephyr's descriptor layer carries exactly this distinction as a compile-time switch on the C library in use. | [V C4], [V Z7], [L T1] |

### 2.5 Numeric constants and type sizes

#### 2.5.1 errno (newlib 4.4.0) [L T1 `sys/errno.h`]

Cross-checks: Zephyr's minimal C library uses the same numbers for all 37 values compared [V Z9]; picolibc likewise
[V C4]. littlefs uses the Linux numbers with a minus sign [L T3]; they agree with newlib up to 34 and for 61.

| Name | newlib | Name | newlib | Name | newlib |
|---|---|---|---|---|---|
| `EPERM` | 1 | `EEXIST` | 17 | `EDOM` | 33 |
| `ENOENT` | 2 | `EXDEV` | 18 | `ERANGE` | 34 |
| `ESRCH` | 3 | `ENODEV` | 19 | `EDEADLK` | 45 |
| `EINTR` | 4 | `ENOTDIR` | 20 | `ENODATA` | 61 |
| `EIO` | 5 | `EISDIR` | 21 | `ENOSYS` | 88 |
| `ENXIO` | 6 | `EINVAL` | 22 | `ENOTEMPTY` | 90 |
| `E2BIG` | 7 | `ENFILE` | 23 | `ENAMETOOLONG` | 91 |
| `ENOEXEC` | 8 | `EMFILE` | 24 | `EOPNOTSUPP` | 95 |
| `EBADF` | 9 | `ENOTTY` | 25 | `ETIMEDOUT` | 116 |
| `ECHILD` | 10 | `ETXTBSY` | 26 | `ENOTSUP` | 134 |
| `EAGAIN` (= `EWOULDBLOCK`) | 11 | `EFBIG` | 27 | `EILSEQ` | 138 |
| `ENOMEM` | 12 | `ENOSPC` | 28 | `EOVERFLOW` | 139 |
| `EACCES` | 13 | `ESPIPE` | 29 | `ECANCELED` | 140 |
| `EFAULT` | 14 | `EROFS` | 30 | `ENOTRECOVERABLE` | 141 |
| `EBUSY` | 16 | `EPIPE` | 32 | `EOWNERDEAD` | 142 |

All values are below 256, so a firmware-internal table can hold one in a byte.

littlefs result codes [L T3 `lfs.h` lines 71-85] against newlib:

| littlefs | Value | newlib errno of the same meaning | Same number? |
|---|---|---|---|
| `LFS_ERR_IO` | -5 | `EIO` 5 | yes |
| `LFS_ERR_NOENT` | -2 | `ENOENT` 2 | yes |
| `LFS_ERR_EXIST` | -17 | `EEXIST` 17 | yes |
| `LFS_ERR_NOTDIR` | -20 | `ENOTDIR` 20 | yes |
| `LFS_ERR_ISDIR` | -21 | `EISDIR` 21 | yes |
| `LFS_ERR_BADF` | -9 | `EBADF` 9 | yes |
| `LFS_ERR_FBIG` | -27 | `EFBIG` 27 | yes |
| `LFS_ERR_INVAL` | -22 | `EINVAL` 22 | yes |
| `LFS_ERR_NOSPC` | -28 | `ENOSPC` 28 | yes |
| `LFS_ERR_NOMEM` | -12 | `ENOMEM` 12 | yes |
| `LFS_ERR_NOATTR` | -61 | `ENODATA` 61 | yes |
| `LFS_ERR_NOTEMPTY` | -39 | `ENOTEMPTY` 90 | **no** |
| `LFS_ERR_NAMETOOLONG` | -36 | `ENAMETOOLONG` 91 | **no** |
| `LFS_ERR_CORRUPT` | -84 | (84 is `ELIBBAD` in newlib; `EILSEQ` is 138) | **no** |

Today `fs/kw_fs.c` `map()` folds these into the kw codes: `NOTDIR`, `ISDIR`, `INVAL`, `BADF`, `NAMETOOLONG`, `FBIG` all
become `KW_EINVAL`, `NOTEMPTY` becomes `KW_EBUSY`, everything unknown `KW_EIO` [L T4 `fs/kw_fs.c:43-61`]. A POSIX layer on
top of `kw_fs_*` can therefore report only `ENOENT`, `EEXIST`, `ENOSPC`, `ENOMEM`, `EBUSY`, `EINVAL`, `EPERM`, `EIO` for
files.

Present kw result codes [L T4 `kw.h:14-24`, `kw_fs.h:40-42`]: `KW_ETIMEOUT` -1, `KW_EAGAIN` -2, `KW_EINVAL` -3, `KW_EISR` -4,
`KW_EPERM` -5, `KW_ENOMEM` -6, `KW_EBUSY` -7, `KW_EEXIST` -8, `KW_ENOEXEC` -9, `KW_EVERSION` -10, `KW_ENOENT` -11,
`KW_ENOSPC` -12, `KW_EIO` -13. None of them equals the newlib number of the same name.

#### 2.5.2 Open flags, `fcntl`, seek, access, descriptors

| Name | newlib 4.4.0 [L T1 `sys/_default_fcntl.h`, `sys/unistd.h`] | picolibc main [V C4] | Zephyr [V Z7] | littlefs [L T3] |
|---|---|---|---|---|
| `O_RDONLY` / `O_WRONLY` / `O_RDWR` | 0 / 1 / 2 | 0 / 1 / 2 | 0 / 1 / 2 | 1 / 2 / 3 |
| `O_ACCMODE` | 3 | 3 | 3 | - |
| `O_APPEND` | 0x0008 | 0x0400 | follows the C library | 0x0800 |
| `O_CREAT` | 0x0200 | 0x0040 | follows the C library | 0x0100 |
| `O_TRUNC` | 0x0400 | 0x0200 | follows the C library | 0x0400 |
| `O_EXCL` | 0x0800 | 0x0800 | 0x0800 | 0x0200 |
| `O_SYNC` | 0x2000 | 0x2000 | - | - |
| `O_NONBLOCK` | 0x4000 | 0x4000 | 0x4000 | - |
| `O_NOCTTY` | 0x8000 | 0x8000 | - | - |
| `O_CLOEXEC` | 0x40000 | 0x40000 | - | - |
| `O_DIRECTORY` | 0x200000 | 0x200000 | - | - |
| `F_DUPFD` / `F_GETFD` / `F_SETFD` / `F_GETFL` / `F_SETFL` | 0 / 1 / 2 / 3 / 4 | same | 0 / - / - / 3 / 4 | - |
| `F_DUPFD_CLOEXEC`, `FD_CLOEXEC`, `AT_FDCWD` | 14, 1, -2 | 14, 1, -2 | - | - |
| `SEEK_SET` / `SEEK_CUR` / `SEEK_END` | 0 / 1 / 2 | [M] same | 0 / 1 / 2 [V Z9] | 0 / 1 / 2 |
| `F_OK` / `X_OK` / `W_OK` / `R_OK` | 0 / 1 / 2 / 4 | [M] same | - | - |
| `STDIN_FILENO` / `STDOUT_FILENO` / `STDERR_FILENO` | 0 / 1 / 2 (also fixed by POSIX [V S6]) | | | |

Two properties worth using: in newlib `(oflag & O_ACCMODE) + 1` is a bit mask "1 = readable, 2 = writable" (the header
says so in comments), and that value **is** the littlefs access mode. Translation of the other flags, newlib to littlefs:
`O_CREAT` 0x0200 -> 0x0100, `O_EXCL` 0x0800 -> 0x0200, `O_TRUNC` 0x0400 -> 0x0400 (unchanged), `O_APPEND` 0x0008 -> 0x0800.

#### 2.5.3 Types and structures as newlib 4.4.0 defines them for 32-bit ARM [P `types_probe.c`, `out/stat_probe.c`; M0 and M3 identical]

| Type | Bytes | Note |
|---|---|---|
| `time_t` | 8 | 64-bit |
| `struct timespec` | 16 | `tv_sec` at 0 (8 bytes), `tv_nsec` at 8 (4 bytes), 4 bytes padding |
| `struct timeval` | 16 | not visible in strict ISO mode |
| `off_t`, `ssize_t`, `size_t`, `mode_t`, `pid_t`, `clockid_t`, `useconds_t`, `clock_t` | 4 each | `off_t` is 32-bit |
| `dev_t`, `ino_t` | 2 each | |
| `struct stat` | 88 | `st_dev` 0, `st_ino` 2, `st_mode` 4 (4 bytes), `st_nlink` 8, `st_uid` 10, `st_gid` 12, `st_rdev` 14, `st_size` 16 (4 bytes), `st_atim` 24, `st_mtim` 40, `st_ctim` 56, `st_blksize` 72, `st_blocks` 76 |
| `FILE` | 104 | default headers |
| `struct _reent` | 320 | default headers (the nano library's own instance is 76 bytes) |
| `pthread_t`, `pthread_mutex_t`, `pthread_cond_t`, `pthread_key_t` | 4 each | all `__uint32_t`: **handles**, not objects |
| `pthread_attr_t` | 32 | `is_initialized, stackaddr, stacksize, contentionscope, inheritsched, schedpolicy, schedparam, detachstate` |
| `pthread_mutexattr_t`, `pthread_once_t` | 8 each | |
| `struct sched_param` | 4 | `sched_priority` |

| Constant | newlib 4.4.0 value [L T1] |
|---|---|
| `PTHREAD_MUTEX_INITIALIZER`, `PTHREAD_COND_INITIALIZER` | `0xFFFFFFFF` (a statically initialised mutex therefore sits in `.data`, 4 bytes of load image, not in `.bss`) |
| `PTHREAD_ONCE_INIT` | `{ 1, 0 }` |
| `PTHREAD_CREATE_DETACHED` / `_JOINABLE` | 0 / 1 |
| `PTHREAD_MUTEX_NORMAL` / `_RECURSIVE` / `_ERRORCHECK` / `_DEFAULT` | 0 / 1 / 2 / 3 (need `_UNIX98_THREAD_MUTEX_ATTRIBUTES`) |
| `PTHREAD_PRIO_NONE` / `_INHERIT` / `_PROTECT` | 0 / 1 / 2 |
| `SCHED_OTHER` / `SCHED_FIFO` / `SCHED_RR` | 0 / 1 / 2 |
| `CLOCK_REALTIME` | 1 |
| `CLOCK_MONOTONIC` | 4 (only with `_POSIX_MONOTONIC_CLOCK`) |
| `TIMER_ABSTIME` | 4 |
| `CLOCKS_PER_SEC` | 1000 |
| `S_IFMT` / `S_IFIFO` / `S_IFCHR` / `S_IFDIR` / `S_IFBLK` / `S_IFREG` | 0170000 / 0010000 / 0020000 / 0040000 / 0060000 / 0100000 (Zephyr uses the same octal values [V Z7]) |
| `EXIT_SUCCESS` / `EXIT_FAILURE` | 0 / 1 |
| `EOF`, `BUFSIZ`, `FOPEN_MAX` | -1, 1024, 20 |
| `OPEN_MAX`, `PATH_MAX`, `NAME_MAX` (`sys/syslimits.h`) | 64, 1024, 255: far above anything kw-rtos will provide |

#### 2.5.4 ioctl command encoding

| Field | Bits | Values | Source |
|---|---|---|---|
| number | 7:0 | | [V K1], [V X5] |
| group ("type", an ASCII letter by convention) | 15:8 | | [V K1], [V X5] |
| size of the argument | 29:16 (14 bits) | | [V K1], [V X5] |
| direction | 31:30 | 00 none, 01 write (caller's data go to the driver), 10 read, 11 both | [V K1]; NuttX names them `_IOC_NONE` 0, `_IOC_WRITE` 1, `_IOC_READ` 2 [V X5] |

NuttX uses this layout (and falls back to group and number only where `int` is 16 bits) and assigns one
group number per driver class: terminal 0x01, watchdog 0x02, file 0x03, disk 0x04, block 0x05, MTD 0x06, ..., timer 0x16,
I2C 0x21, SPI 0x22, GPIO 0x23 [V X5]. Its generic file commands include "bytes readable", "bytes queued for sending",
"space in the send queue" and "non-blocking on/off" [V X5]. Zephyr's descriptor layer reserves commands below 0x100 for
`fcntl` and uses 0x100.. for its own operations (fsync, lseek, set-lock, stat, truncate, mmap) [V Z7]; it thereby routes
`lseek`, `fsync` and `fstat` **through the ioctl method** instead of adding methods.

### 2.6 How other small systems build this layer

#### 2.6.1 Descriptor table and file operations

| | Zephyr | NuttX | RT-Thread (DFS v1) | FreeRTOS+POSIX |
|---|---|---|---|---|
| Descriptor table | one global static array `fdtable[ZVFS_OPEN_SIZE]` [V Z8] | per task group: a two-level array of pointers, rows of `CONFIG_NFILE_DESCRIPTORS_PER_BLOCK`, protected by a spinlock [V X5, X2] | global, at most `DFS_FD_MAX` open files (the manual's example value is 4) [V R1] | none: no file I/O at all [V F1] |
| Entry | `obj`, `vtable`, atomic `refcount`, **a mutex and a condition variable per entry**, `offset`, `mode` [V Z8] | `struct file`: `f_oflags`, `f_refs`, `f_pos`, `f_inode`, `f_priv`; plus `struct fd`: pointer to the file, close-on-exec flag [V X5] | `struct dfs_file`: `magic` (0xfdfd), `flags`, `ref_count`, `pos`, `vnode`, `data` [V R2] | - |
| Free slot search | linear scan for the first entry with reference count 0, under a global lock; failure is `ENFILE` [V Z8] | | | |
| 0 / 1 / 2 | entries pre-initialised with a stdio method table: write goes to the C library's stdout hook, read returns 0, ioctl fails, no close method [V Z8] | | | |
| Methods | `read`, `write`, `close`, `ioctl(obj, request, va_list)`, poll helpers; everything else is an ioctl request [V Z7] | `open`, `close`, `read`, `write`, `seek`, `ioctl(filep, cmd, unsigned long arg)`, `truncate`, `poll`, `readv`, `writev`, optional `mmap`, `unlink` [V X5] | `open`, `close`, `ioctl(fd, cmd, args)`, `read`, `write`, `flush`, `lseek`, `getdents`, `poll` [V R2] | - |
| First argument of a method | the bare object pointer (`void *obj`): the driver does not see flags or position [V Z7] | `struct file *` (flags, position, private pointer, inode) [V X5] | `struct dfs_file *` [V R2]; the device layer below takes `(dev, pos, buffer, size)` and keeps the open flags in the device [V R1] | - |
| Device naming | no `/dev`; devices are found by name through the device API | `register_driver(path, fops, mode, priv)` puts a node into an in-memory pseudo file system; there are no major/minor numbers, the pseudo file system is the registry, so an open needs no second lookup; real file systems are mounted into the pseudo root [V X1, X2] | devices appear under `/dev` through a "devfs" file system type [V R1] | - |
| Per-call locking | per-entry mutex around read/write/lseek; ioctl without it [V Z8] | | | |

#### 2.6.2 Threads, errno, system calls, clean-up

| | Zephyr | NuttX | RT-Thread | FreeRTOS+POSIX |
|---|---|---|---|---|
| `pthread_mutex_t` | a 32-bit handle = index into a static pool of kernel mutexes, with a marker bit; a `PTHREAD_MUTEX_INITIALIZER` object gets its pool slot on first use, under a lock; pool exhausted: `ENOMEM` from init, `EINVAL` from lock [V Z10] | | a structure containing the kernel mutex and attributes [V R1] | a structure containing a static kernel semaphore, an "initialised" flag, the owner and the attributes [V F1] |
| `pthread_t` | handle into a pool [M] | | pointer to the thread control block; `pthread_create` allocates it and the POSIX data dynamically [V R1] | |
| `pthread_cond_t` | handle [M] | | contains a kernel semaphore [V R1] | flag + pointer to an array of waiting tasks (default 4 waiters) [V F1] |
| `sem_t` | | | wraps a kernel semaphore [V R1] | static kernel semaphore + value [V F1] |
| errno | `errno` is `*z_errno()`; with newlib `__errno()` returns that pointer [V Z9, Z11] | internal calls (`nx_open` ...) return a negated errno; only the public wrappers set errno [V X5] | | |
| System calls | each API has an implementation function and, for user mode, a generated verification function; the generated inline wrapper traps only when the caller is in user mode, and **with user mode configured out every API is a direct call of the implementation** [V Z5] | "flat" build: kernel and applications are one image in one address space, plain calls; "protected" build (MPU): proxies in user space marshal up to 6 parameters into a software interrupt, stubs in the kernel call the real function; both are **generated from a table (`syscall.csv`)** with name, header, condition, return type and parameter types [V X3, X4] | | |
| Pointer checking | macros check kernel objects and user buffers; buffers are copied into kernel memory before use where time-of-check/time-of-use matters; a failed check kills the caller [V Z5] | | | |
| Variadic calls across the boundary | | `open` is listed with one optional fixed parameter; truly variadic functions cannot be system calls [V X3] | | |
| What a task/process owns | one address space; "apps run in the context of a single process" [V Z1] | file descriptors belong to the task group [V X2]; in a flat build the heap is shared and memory a task allocated is **not** freed when it exits: the documentation tells authors to free everything themselves and says automatic clean-up was judged unreliable and too costly [V X4] | | |
| Scope | subset of POSIX.1-2017, opt-in, "thin layer" on the kernel [V Z1, Z4] | | pthreads, semaphores, message queues, file API [V R1] | "a small subset" of the threading API; cannot port a POSIX application by itself [V F1] |

Zephyr's loadable extensions are the nearest precedent for the module side (details in `research/zephyr-structure.md`):
exports by macro, grouped (`SYSCALL`, `LIBC`, `DEVICE`), optional replacement of names by a pointer-sized hash; the C
library group that Zephyr exports by hand is `strcpy strncpy strlen strcmp strncmp memcmp memcpy memset memmove strtoul
sprintf` plus the ARM EABI memory helpers [V Z6 for groups and hashing; the list of names is from the sibling notes]. An
extension is not in any user memory domain until the application adds it [V Z6].

### 2.7 System-call entry facts

| Fact | Source |
|---|---|
| Cortex-M: unprivileged software cannot use `CPS` (so it cannot mask interrupts), has limited `MSR`/`MRS` access, and cannot access the system timer, NVIC or system control block. It enters privileged software with `SVC`. | [V A1 2.1.1] |
| `CONTROL` register: bit 0 `nPRIV` (0 privileged, 1 unprivileged Thread mode), bit 1 `SPSEL` (0 MSP, 1 PSP), bit 2 `FPCA`. Handler mode is always privileged; only privileged software can write `CONTROL`. | [V A1 Table 2-10] |
| `SVC #imm`: `imm` 0..255, ignored by the processor; the handler finds it through the stacked PC. Exception number 11 (`SVCall`), vector at 0x0000002C, configurable priority. | [V A1 3.12.10, Table 2-16] |
| Exception frame: eight words; from the lowest address: R0, R1, R2, R3, R12, LR, PC, xPSR. The stacked PC is the address of the next instruction. `EXC_RETURN` in LR tells which stack holds the frame: 0xFFFFFFF1 handler/MSP, 0xFFFFFFF9 thread/MSP, 0xFFFFFFFD thread/PSP (0xFFFFFFE1/E9/ED with floating-point state). | [V A1 2.3.7, Figure 2-3, Table 2-17] |
| ARMv7-M MPU (Cortex-M4 guide): 8 regions; smallest region 32 bytes; size is a power of two (`SIZE` field); regions of 256 bytes and more have 8 sub-regions that can be disabled; a higher-numbered region wins on overlap; the background region is for privileged code only. Access permission `AP` 001 = privileged read-write / unprivileged none, 010 = privileged read-write / unprivileged read-only, 011 = full access, 110 = read-only for both. | [V A1 4.5] |
| Thumb encoding of `SVC` (0xDF00 + imm8); "Cortex-M0 has neither an MPU nor an unprivileged level, Cortex-M0+ has both as options" | [M] |
| RISC-V: `ECALL` from U-mode raises exception code 8, from S-mode 9, from M-mode 11. The exception program counter holds the address of the `ECALL` itself, so the handler must add 4 before returning. `mtvec` mode 0 = direct, 1 = vectored. | [V RV1] |
| RISC-V PMP: up to 64 entries (implementations may have 0, 16 or 64); address matching modes OFF, TOR (top of range), NA4, NAPOT (power of two, at least 8 bytes); checks apply to S and U mode, and to M mode only for locked entries or through `MPRV`. | [V RV1] |
| Zephyr on user mode: a user thread may by default touch only its own stack; program text and read-only data are readable by all threads; everything else must be granted through memory domains. | [V Z5] |

### 2.8 Present kw-rtos facts this layer must fit [L T4 unless noted]

| Fact | Where |
|---|---|
| An application module is declared with `KW_APP(name, version, main, stack_size, prio)`; its entry is `int main(void *arg)`; the loader runs it in its own thread and records the return value. There is no `argc`/`argv`. | `include/kw/kw_module.h:59-71`, `mod/kw_module.c:189-209` |
| An app that does not return from `main` (thread exit, kill, fault) stays "live" and is never reaped. | `mod/kw_module.c:189-194`; [N `understand/modules.md` trap T11] |
| `kw_thread_abort()` does not release mutexes the thread holds. | `include/kw/kw.h:200-202` |
| **`struct kw_file` already exists**: it is the tag of `kw_file_t`, the littlefs file object (168 bytes with a 64-byte cache). The open-file structure proposed in `research/linux-driver-model.md` 3.2.1 uses the same tag; the two cannot be included together (found when the probe failed to compile). | `include/kw/kw_fs.h:80-86` |
| `kw_fs_read` / `kw_fs_write` check the access mode themselves and return `KW_EPERM`; `kw_fs_seek` returns what `lfs_file_seek` returns, the new position. | `fs/kw_fs.c:140-159`, `third_party/littlefs/lfs.h:645` |
| Kernel list heads are circular (`next = prev = self`), so an all-zero `kw_mutex_t`, `kw_cond_t` or `kw_sem_t` is **not** a valid object. | `kernel/kw_internal.h:144`, `kernel/kw_sync.c:7-14, 95-104, 403-407` |
| The first word of every thread stack holds the overflow marker 0xC0DEFACE; the optional MPU guard write-protects the lowest 32 bytes. | `kernel/kw_internal.h:49`, `kernel/kw_kernel.c:870`, `include/kw/kw_config.h:50-54` |
| `kw_heap`: first fit, 8-byte block header (size, tag), 8-byte alignment, minimum block 16 bytes, own spinlock. | `kernel/kw_heap.c:1-22` |
| Object sizes on 32-bit ARM: `kw_thread_t` 160, `kw_mutex_t` 32, `kw_sem_t` 28, `kw_cond_t` 12, `kw_heap_t` 24, `kw_rwlock_t` 32, `kw_evt_t` 28, `kw_timer_t` 48. | [P `tcb_layout.c`] |
| `kw_thread_t` has exactly one hole: 3 bytes after `sched_lock` (offset 116). A new `int` member makes it 168 bytes (alignment 8). | [P `tcb_layout.c`] |
| `KW_MS(ms)` is a 64-bit multiply and divide; with a run-time argument it calls `__aeabi_uldivmod`. | `include/kw/kw.h:30`; confirmed [P]: the first version of the probe's `ioctl` pulled `__aeabi_uldivmod` and `__aeabi_ldivmod` that way |
| The shell has its own `printf` (536 bytes on M3: `%s %c %d %u %x %p %%`, `-`, `0`, width) and tokenises a line into at most 8 arguments. | [N `understand/fw-work-shell.md`], `include/kw/kw_shell.h` |
| littlefs calls need 1.3 to 2.0 KB of stack on the calling thread. | [N `understand/footprint.md` 1.10, 1.13] |
| 64-bit division helpers cost 904 bytes on Cortex-M3 and about 1,050 bytes of helpers on Cortex-M0; the footprint notes propose removing the kernel's uses. | [N `understand/footprint.md` 1.11] |

### 2.9 Measurements of a prototype layer [P `proto/measure.sh`; objects only, `-Os -ffreestanding -ffunction-sections`, compiled against the repository's real `kw/kw.h` and `kw/kw_fs.h`]

| Probe file | Content | Code M0 | Code M3 | Read-only data | RAM |
|---|---|---|---|---|---|
| `kwp_fd_tuned.c` | 8-entry descriptor table (16-byte entries) + one shared console entry, `open`, `close`, `read`, `write`, `lseek`, `ioctl` (with "non-blocking" and "time-out" handled in the layer), close-all-of-owner, console set-up, time-out helper for drivers, errno helpers | 702 | 696 | 6 | 148 |
| same with owner check on every call | | 714 | 724 | 6 | 148 |
| `kwp_fd.c` | first version: variadic `open`/`ioctl`, `KW_MS()` on a run-time value | 798 | 768 | 6 | 148 |
| `kwp_fsdev.c` | littlefs files behind the five file operations (flag translation, object pool, seek/sync/size through `ioctl`) + kw-result-to-errno table | 316 | 312 | 82 | 4 + file objects |
| `kwp_stdio.c` | format core (`%d %i %u %x %X %p %s %c %%`, `-`, `0`, width, `*`, precision for strings, `l`/`h`/`z` accepted) + `printf`, `vdprintf`, `snprintf`, `vsnprintf`, `puts`, `putchar`, `getchar`; no `FILE`, 32-byte stack buffer | 960 | 1,016 | 9 | 0 |
| same with `%lld %llu %llx` | (every number then goes through the 64-bit division helper) | 1,072 | 1,112 | | |
| `kwp_time.c` | `clock_gettime`, `nanosleep`, `usleep`, `sleep`, absolute-time-to-ticks | 312 | 282 | 0 | 0 |
| `kwp_proc.c` | owner lookup, `__errno`, `exit`, `malloc`, `free`, `calloc` | 200 | 190 | 0 | 0 |
| `kwp_pthread.c` | handles variant: 6 thread functions, 5 mutex, 6 condition variable, 7 semaphore functions | 810 | 766 | 8 | 0 |
| `kwp_pthread_inline.c` | same functions, kernel object embedded in the POSIX type | 636 | 620 | 8 | 0 |
| `kwp_more.c` | `unlink rmdir mkdir rename stat fstat fsync isatty fcntl opendir readdir closedir atexit` (+ runner) `perror` | 538 | 532 | 14 | 0 |
| `kwp_gate.c` | isolation only: range check, string check, 6 verification wrappers, 15-entry call table, dispatcher | 406 | 418 | 60 | 0 |
| `kwp_libc.c` | plain C `memcpy memset memmove memcmp memchr strlen strcmp strncmp strcpy strncpy strchr strrchr strtol atoi` | 452 | 490 | 0 | 0 |

Largest functions (M0 / M3 bytes): `open` 208 / 212, `ioctl` 108 / 104, `fd_get` 60 / 60, `close` 60 / 60, `read` and
`write` 48 / 44 each, format core 464 / 512, number output 200 / 198, `pthread_create` 124 / 124, littlefs `open` adapter
124 / 112, `nanosleep` 104 / 100, `exit` 62 / 58, `malloc` 40 / 38, `__errno` 16 / 16, `clock_gettime` 52 / 56 (plus the
64-bit division helper), `strtol` 148 / 152, range check 62 / 62, verification wrapper 38 to 86 each (full list:
`proto/out/functions.txt`).

Library helpers the prototype needs from the firmware: `strcmp`, `strncmp`, `strlen`, `memset`, `memcpy`;
`__aeabi_uldivmod` (`clock_gettime`, absolute time-outs); on Cortex-M0 also `__aeabi_uidiv`, `__aeabi_uidivmod`,
`__aeabi_idiv`, `__aeabi_lmul`, `__gnu_thumb1_case_sqi`.

---

## 3. Recommendations for kw-rtos

Everything here is [D]. Sizes repeat the [P] numbers of 2.9 or are marked [E].

### 3.1 The decisions in one table

| Question | Recommendation | Main reason |
|---|---|---|
| Whose constants | newlib 4.4.0 numbers (2.5), written into SDK-owned headers | the only C library on the build machine; Zephyr made the same choice for errno; picolibc differs in three open flags |
| Where formatted output lives | integer-only `printf` family in the firmware, exported; a module that needs floating point links its own | about 1.0 KB once, against 2.5 to 4.2 KB of code and up to 424 bytes of RAM in every module |
| String and memory functions | exported by the firmware | the firmware has them anyway; an import costs 8 bytes (Thumb-2) or 16 bytes (Thumb-1) per module [E], a private copy 14 to 46 bytes |
| Heap | none in the kernel; an optional private heap per module, size declared by the module, allocator = the existing `kw_heap` | freed as a whole when the module ends; about 110 bytes of wrappers |
| errno | one `int` at the top of every thread stack, reached through the exported `__errno()` | no growth of the thread control block; writable by an unprivileged thread |
| Descriptor table | one global table, 16-byte entries, 8 entries by default, owner tag per entry, descriptors 0-2 share one console entry | 148 bytes of RAM; clean-up by owner; least code |
| File operations argument | pointer to the open-file structure (flags, position or time-out, private pointer, device) | as NuttX and RT-Thread; the Zephyr form hides the flags from the driver |
| `lseek`, `fsync`, `fstat`, non-blocking switch | reserved ioctl commands | keeps the driver interface at the five mandated operations |
| POSIX object types | 32-bit handles (the types newlib's own headers declare) | no kernel structure layout inside a module; works unchanged with isolation |
| Isolation | same exported names; the export generator points gated names at trap stubs when `KW_CFG_USERSPACE` is on; everything else behind that option | nothing remains in the default build |

### 3.2 What a module looks like

```c
/* built with the module SDK; not linked against the firmware */
#include <stdio.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    int fd = open("/dev/uart0", O_RDWR);
    if (fd < 0) { printf("open failed: %d\n", errno); return 1; }
    write(fd, "hi\n", 3);
    close(fd);
    return 0;
}
```

- **Entry**: the loader calls `main(argc, argv)` in the module's main thread and then behaves as if `exit(return value)`
  had been called. No start-up code in the module: `.data` is part of the image, `.bss` is cleared by the loader,
  constructors are not supported today. The module description gets the standard `main` signature in place of
  `int main(void *arg)`.
- **Arguments**: the loader copies the command line (the shell already splits it, at most 8 words) to the top of the
  module's main stack and builds the pointer array there, so the strings are owned by the module and writable. Limits as
  configuration: number of arguments (8) and total bytes (64). About 100 bytes of loader code [E].
- **Build flags the SDK must fix**: `-ffreestanding` (no rewriting of `printf` into `puts`/`putchar`/`fputs`),
  `-nostdlib` with `-lgcc` only (a stray `-lc` would silently pull newlib's 28 to 37 KB `printf` into the module instead
  of importing the firmware's), and the language mode: with the project's `-std=c11` the POSIX names are hidden by newlib
  headers; use `-std=gnu11` or add `-D_DEFAULT_SOURCE`.
- **Headers**: section 3.12.

### 3.3 The descriptor layer

#### 3.3.1 Table: where and how big

| Option | RAM | Code | Notes |
|---|---|---|---|
| A. One global table, owner tag in each entry (**recommended**) | `KW_CFG_POSIX_OPEN_MAX` x entry + one shared console entry + lock: 148 bytes for 8 x 16 [P] | M0 702, M3 696 bytes [P] | Descriptor numbers are global. Clean-up = scan for the owner. With isolation an owner comparison per call: M0 +12, M3 +28 bytes [P]. |
| B. One table per module, inside the module's memory block | pays only while the module runs; size from the module description | a look-up of the caller's module on every call, about +20 to 40 bytes [E] | Numbers are private to the module, so no owner check; per-module redirection of 0/1/2 becomes possible; firmware code that wants descriptors needs a table of its own. |
| C. Per thread | - | - | no benefit; POSIX descriptors are per process |

Entry layouts:

| Bytes | Members | Loses |
|---|---|---|
| 8 | device pointer, flags (16 bit), owner, state | no per-open pointer and no position: plain character devices only |
| 12 | device pointer, one word shared by "position", "time-out" and "file-system object", flags, owner, in-use | drivers get no private per-open pointer (they use the device's data) |
| 16 (**recommended**; the size `research/linux-driver-model.md` proposes) | device pointer, position-or-time-out word, private pointer, flags (16 bit), owner (8 bit), in-use/reference count (8 bit) | nothing needed here |
| for comparison | Zephyr: object, method table, reference count, mutex, condition variable, offset, mode [V Z8]; RT-Thread: 6 members, about 24 bytes [V R2, size computed]; NuttX: 5 members plus a separate descriptor structure [V X5] | |

The position and the I/O time-out can share one word: a seekable object (flash, eMMC, file) does not block for data, and
a stream device (UART, I2C slave) has no position.

**Name clash to resolve**: the tag `struct kw_file` is taken by the littlefs file object (2.8). The open-file structure
needs another name (the probe uses `struct kw_ofile`), or the existing one is renamed, which would change a public header.

#### 3.3.2 Descriptors 0, 1, 2

- All three refer to one statically allocated open-file entry bound to the console device that the board description
  marks as chosen. They are not in the table (saves two entries), cannot be closed (`close` returns 0 and does nothing),
  and `isatty()` is `fd < 3`. Zephyr pre-initialises entries 0-2 of its table with a console method table [V Z8];
  sharing one entry outside the table is this note's variation.
- No console on the board: the generator emits a null device whose write discards and whose read returns 0.
- Input is raw bytes from the console driver. Line editing and echo belong to the shell. **Who reads the console while
  both the shell and a module want input is a policy that must be decided** (4.1).
- Output from several threads interleaves at `write` granularity (the stdio probe flushes every 32 bytes).

#### 3.3.3 Path resolution

| Rule | Detail |
|---|---|
| A path that starts with `/dev/` names a device | Look the rest up in the generated name table: `{ const char *name; const struct kw_device *dev; }`, 8 bytes per node plus the string, linear `strcmp` (at most a dozen nodes). Unknown name: `ENOENT`. Device not ready: `ENXIO`. This is NuttX's "the name table is the registry, there are no device numbers" [V X2] without a pseudo file system. |
| Every other path is a littlefs path, passed on unchanged | One mounted file system. No current directory, no relative paths (reject or treat as absolute: decide once). Components up to 63 characters (`LFS_NAME_MAX` in the present build). A directory called `/dev` on the flash is unreachable: reserve the name. |
| Alternative for the table | `{ 32-bit hash; device }` without strings saves the strings (about 6 bytes per node) but makes `ls /dev` and error messages impossible. Not worth it at this table size. |
| Device nodes added by driver modules | either the firmware's board description already contains the node (the frame's run-time binding case), or a small RAM list is searched after the ROM table. Only needed if driver modules may create new names. |

Making the file system a pseudo device (one `struct kw_driver` whose five operations forward to `kw_fs_*`) removes every
"is it a file or a device" branch from `read`, `write`, `close` and `ioctl`: M0 316, M3 312 bytes of code + 82 bytes of
tables [P]. `open` passes the path to that driver through the private pointer of the fresh entry.

File objects: a pool of `KW_CFG_POSIX_FILES_MAX` `kw_file_t` (168 bytes each [N footprint]); default 2 gives 336 bytes.
With 0 the adapter is not built and only devices can be opened.

#### 3.3.4 What a driver's file operation receives

```c
/* shape only; names are for the design phase */
struct kw_ofile {                       /* one open, 16 bytes */
    const struct kw_device *dev;        /* NULL: free entry                                        */
    union { uint32_t pos; uint32_t timeout; } u;   /* seekable: position.  stream: ticks, 0 = forever */
    void    *priv;                      /* class core / driver / file-system object                */
    uint16_t flags;                     /* access mode, O_NONBLOCK, O_APPEND (newlib bit values)   */
    uint8_t  owner;                     /* module id, 0 = firmware                                 */
    uint8_t  busy;                      /* in use (a reference count if dup() is ever added)       */
};
int (*read)(struct kw_ofile *f, void *buf, uint32_t len);   /* bytes, or a negative errno value */
```

- The operations return a count or a **negative errno number** (newlib values). Only the outermost exported function
  converts that into `-1` + errno (`kwp_ret`, 22 bytes [P]). Kernel result codes (`KW_E...`) are translated once at the
  place they are produced, with a 14-byte table (20 bytes of code [P]). Renumbering the `KW_E...` codes to negative errno
  values would remove the table but changes the public kernel header; not recommended.
- `open` and `ioctl` are implemented with fixed parameters (`open(path, oflag, mode)`, `ioctl(fd, request, void *arg)`)
  although their prototypes are variadic. NuttX treats `open` the same way in its system-call table [V X3]. That integer
  and pointer arguments of a variadic call travel in the same registers as fixed ones on the 32-bit ARM and RISC-V calling
  conventions is [M] and must be checked for RISC-V when a compiler is available. Together with the 32-bit tick
  conversion this saves about 100 bytes [P, M0: 798 -> 702].
- `lseek` is `ioctl(KW_FIOSEEK, {offset, whence})`; a driver that does not know the command returns `ENOTTY` and the
  layer reports `ESPIPE`. `fsync` and `fstat` use two more reserved commands. Zephyr does exactly this [V Z7].
- Reserve a command for readiness now (`poll`, optional tier), so that it does not need a sixth operation later
  (open question 5 of `research/linux-driver-model.md`).

#### 3.3.5 Blocking, time-outs, `O_NONBLOCK`

| Case | Behaviour | Basis |
|---|---|---|
| default | `read` blocks until at least one byte is available and returns what is there (short counts are normal); `write` blocks until everything is accepted | [V S2] |
| `O_NONBLOCK` at `open`, or switched later | nothing blocks; `-1` with `EAGAIN` when no byte can be transferred | [V S1, S2] |
| switching later | tier 1: `ioctl(fd, FIONBIO, &on)`, handled inside the layer (no driver code); tier 2: `fcntl(fd, F_SETFL, O_NONBLOCK)` mapped onto the same | |
| time-out | not a POSIX `read` concept. Proposed: a generic command "I/O time-out in milliseconds" stored in the open-file word; expiry returns `-1` with `ETIMEDOUT` (so that 0 keeps meaning end of file) | [D]; alternative conventions exist (4.1) |
| how the driver learns it | one helper, M0 20, M3 22 bytes [P]: `O_NONBLOCK` -> `KW_NO_WAIT`; time-out word set -> that many ticks; otherwise `KW_FOREVER`. Every blocking kernel call in a driver takes this value. | |
| readiness for several descriptors | optional tier: `poll()` on top of the kernel's `kw_poll`, through the reserved ioctl | |

Convert milliseconds to ticks with 32-bit arithmetic, never with `KW_MS()` on a run-time value (2.8).

#### 3.3.6 Close-on-exit, unload and kill

1. Every entry carries the owner id of the thread that opened it. The id is a new one-byte member of the thread control
   block placed in the existing 3-byte hole (2.8): no size change. A thread inherits the id of its creator; the loader
   sets it for a module's main thread. The same byte lets the kernel find all threads of a module.
2. `exit()`, return from `main`, unload and kill all end in the same sequence: stop the module's other threads, close
   every descriptor with that owner (48 bytes [P]), release the module's private heap and image. Closing can block
   (littlefs commits on close), so it runs in thread context: the exiting thread itself for `exit`, the loader's reaper
   for a killed or faulted module.
3. **Stopping a thread that is inside a driver is the dangerous part**: `kw_thread_abort` does not release mutexes
   (2.8), so a thread aborted while it holds a device or file-system mutex leaves that device locked for good. Proposed
   rule: a kill request against a thread that is inside a POSIX call is only recorded and takes effect when the call
   returns. The "inside" count can be kept in the two functions every call already passes through (descriptor look-up and
   result conversion), so it costs about 16 bytes once, not per function [E]. A thread blocked forever in a driver still
   has to be woken: the blocking primitives it sits in must return when a kill is pending (`kw_thread_wakeup`-like), and
   drivers must then return an error instead of retrying. With isolation the same point is "return to user mode".
4. `_exit()` is the same as `exit()` when there is no buffered stdio and `atexit` is not configured.

### 3.4 stdio

| Variant | Firmware cost | Per-module cost | Verdict |
|---|---|---|---|
| Firmware exports `printf vprintf snprintf vsnprintf puts putchar getchar` built on one format core and `write`; no `FILE` | M0 960, M3 1,016 bytes [P]. If the core replaces the shell's own formatter (536 bytes today) the net addition is about 0.5 KB [E]. | one import per function used | **recommended** |
| Module links newlib-nano `printf` | stubs only | 3.7 to 4.2 KB code, 424 bytes RAM [P] | only for modules that need `%f` (then add `nano-vfprintf_float.o`, 1,446 bytes, and the soft-float library) |
| Module links picolibc "minimal"/"integer" printf | - | 1.4 / 1.9 KB for a whole example program according to its documentation [V C3]; not measured, not installed | possible later; mind the flag numbers (2.4) |
| Module links full newlib | - | 28 to 37 KB | never |

Details:

- Conversions: `%d %i %u %x %X %p %s %c %%`, flags `-` and `0`, width, `*`, precision for `%s`; length modifiers `l`, `h`,
  `z` accepted (all 32-bit). `%lld` costs M0 +112, M3 +96 bytes and sends every number through the 64-bit division: leave it a
  build option, default off. No floating point.
- Unknown conversion: stop formatting (the shell's present behaviour) so that arguments are not misread.
- `stdout`/`stderr`/`stdin` without `FILE` objects: Zephyr's minimal C library defines `FILE` as `int` and the three
  streams as small constants cast to `FILE *` [V Z9]. An SDK `stdio.h` can do the same and map `fprintf(stderr, ...)` to
  `dprintf(2, ...)`. With newlib's own `stdio.h` these names reference `_impure_ptr` (2.3.2) and cannot be offered.
- Newline translation (LF to CR LF) is a console-driver flag, not a stdio feature.
- Input: `getchar()` = one-byte `read(0)`. No `scanf` (newlib-nano's is 1.6 KB + the stdio core).

### 3.5 String and memory functions, compiler helpers

| Option | Module pays | Firmware pays |
|---|---|---|
| Firmware exports them (**recommended**) | per function used: one import slot + veneer, 8 bytes on Thumb-2, 16 bytes on Thumb-1 [E: the frame's veneer scheme; Zephyr's veneers have these sizes, see `research/zephyr-structure.md`] | 8 bytes of export table per function; the code is already there (the kernel, loader and littlefs use `memcpy memset memcmp memchr memmove strcmp strncmp strcpy strncpy strlen strchr strspn strcspn` [N footprint 1.12]) |
| Module carries its own copies (static library in the SDK) | 14 to 46 bytes per function used in plain C [P `kwp_libc.c`]; newlib-nano's assembly `strlen` for v7-M is 64 bytes | nothing |

On Thumb-2 the import is always smaller. On Thumb-1 it ties for the four smallest functions (`strlen` 16, `memset` 16,
`strcpy` 14, `memcpy` 18 bytes against a 16-byte import) and wins for the rest. So: export.

- Must be exported in any case, because the **compiler** generates calls to them: `memcpy`, `memset` (verified), and by
  the same mechanism `memmove`, `memcmp` [M for the last two].
- The firmware itself should use small versions: the 13 functions cost 2,188 bytes from full newlib today and 430 bytes
  from newlib-nano [N footprint 1.12]; the plain C set of the probe is M0 452, M3 490 bytes including `strtol` and `atoi`.
- Compiler helpers (`__aeabi_uldivmod`, on Cortex-M0 also `__aeabi_uidiv`, `__aeabi_idiv`, `__aeabi_lmul`, and the
  `switch` helper that cannot be imported) are the loader topic's decision [N `understand/modules.md` 3.4]; the POSIX
  layer only adds users of them (2.9).
- With newlib's `ctype.h` the classification macros need the 257-byte table `_ctype_` as an imported **data** symbol.
  Cheaper: an SDK `ctype.h` with range comparisons (no table, no import).

### 3.6 `malloc` / `free`

- The kernel stays free of dynamic allocation. A user module may declare a heap size in its description; the loader
  reserves that many bytes in the module's memory block and runs `kw_heap_init` on it. `malloc`, `free`, `calloc` are
  exported wrappers that find the calling module by the owner id: 40 / 28 / 42 bytes on M0 [P]. Heap size 0 (default):
  `malloc` returns NULL with `ENOMEM` and costs no RAM.
- The whole heap disappears with the module, so nothing can leak past the module's life. This is the point where the
  NuttX flat build gives up [V X4]; a private heap per module avoids the problem.
- Block overhead is 8 bytes, payload alignment 8, smallest block 16 bytes (2.8).
- `realloc` (optional tier) needs the block size, which the allocator's header already stores: a small accessor in
  `kernel/kw_heap.c` is enough.
- Alternative: the module links newlib-nano's allocator over an `_sbrk` stub: M0 616, M3 588 bytes per module [P] and the
  lock hooks of 2.3.1 if the module has more than one thread.
- With isolation ON the allocator must not run privileged over a user-writable free list (a corrupted list would make
  the kernel write anywhere). Either the allocator code runs unprivileged (then its lock cannot be an interrupt mask,
  [V A1]: unprivileged code cannot use `CPS`) or the module carries its own allocator. Decide in the isolation design.

### 3.7 errno

| Option | RAM | Code | Problems |
|---|---|---|---|
| A. New `int` in the thread control block | +8 bytes per thread (160 -> 168, [P]) | 8 to 12 bytes | kernel memory: not writable by an unprivileged thread; changes the size of a public structure |
| B. Last 8 bytes of every thread's stack area (**recommended**) | 8 bytes of each stack (4 used, 4 keep the alignment) | `__errno()` 16 bytes [P]: thread -> stack base + size - 8 | thread creation must start the stack 8 bytes lower; stack-usage scanning is unaffected because the slot is at the far end from the overflow marker and the MPU guard |
| C. One per module | 4 bytes | | wrong as soon as a module has two threads |
| D. Internal calls return negative errno; a wrapper **in the module** stores it | firmware: nothing | 6 to 12 bytes per wrapper or call site in every module [E] | cost moves into every module; errno location is then the module's business |
| E. newlib's own (`_impure_ptr`) | 76 to 320 bytes per module | | one structure per module, not per thread; switching the pointer per thread is not possible on several cores |

The exported name must be `__errno`, because newlib's header defines `errno` as `(*__errno())` (2.3.1); Zephyr provides
the same function for the same reason [V Z11]. picolibc built with thread-local storage expects a TLS variable instead
[V C2]: another reason for SDK-owned headers. On RISC-V the thread pointer register could hold the address directly [M].

### 3.8 Time

| Function | Mapping | Cost M0 / M3 [P] |
|---|---|---|
| `sleep(s)` | `kw_thread_sleep(s * tick rate)`; returns 0 | 16 / 16 |
| `usleep(us)` | rounded up to ticks | 28 / 22 |
| `nanosleep(req, rem)` | validates `tv_nsec` (`EINVAL` as [V S11]), rounds up, seconds clamped to about 48 days, `rem` set to 0 (there are no signals) | 104 / 100 |
| `clock_gettime(id, ts)` | `CLOCK_MONOTONIC` (4) and `CLOCK_REALTIME` (1) both from `kw_time_us()`; writes a 16-byte `timespec` | 52 / 56 **plus a 64-bit division** |
| absolute time-outs (`pthread_cond_timedwait`, `sem_timedwait`) | absolute time minus now, to ticks | 112 / 88 |

- The 64-bit division is the expensive part (2.8). If the kernel's own uses are removed as the footprint notes suggest,
  `clock_gettime` would be the one function that brings the helper back. Alternatives: the kernel keeps seconds and
  sub-second ticks as two 32-bit counters, or the module does the division itself. Decide together with the footprint
  work.
- The resolution is one tick unless the board has the shared high-resolution clock.
- There is no wall-clock source in the tree. `CLOCK_REALTIME` = monotonic time plus an offset that `clock_settime` sets
  (optional tier, about 60 bytes [E]).
- newlib declares `clock_gettime`/`nanosleep` only with `_POSIX_TIMERS`, and `CLOCK_MONOTONIC` only with
  `_POSIX_MONOTONIC_CLOCK` (2.3.2).

### 3.9 Threads and semaphores on native objects

| POSIX | Native | Notes |
|---|---|---|
| `pthread_create(&t, attr, fn, arg)` | one block from the module heap = thread control block (160) + start function, argument/result, flag + stack; `kw_thread_create` | fails with `EAGAIN` when the module has no heap. Default stack and priority from configuration; `attr` supplies stack size, priority, detach state. A block is 176 bytes + stack, plus the 8-byte heap header [P `out/sz_pth.c`]. |
| `pthread_join(t, &ret)` | `kw_thread_join(..., KW_FOREVER)`, then free the block | `kw_thread_join` already guarantees the stack can be reused when it returns |
| `pthread_exit(ret)` | store the result, `kw_thread_exit()` | for the main thread: see 3.10 |
| `pthread_self()`, `pthread_detach(t)`, `sched_yield()` | pointer to the thread control block as handle; flag; `kw_thread_yield` | a detached thread's block is freed with the module |
| `pthread_mutex_*` | `kw_mutex_t` (recursive, priority inheritance) | every kw mutex is recursive: relocking by the owner succeeds, which POSIX permits for the default type and forbids for `NORMAL`/`ERRORCHECK`. `trylock` maps `KW_EAGAIN` to `EBUSY`. |
| `pthread_cond_*` | `kw_cond_t`; `timedwait` converts the absolute time | `kw_cond_wait` re-acquires the mutex also after a time-out, as POSIX requires |
| `sem_*` | `kw_sem_t` (`sem_init` value, no upper limit) | these report errors through errno ([M]; the header page does not say) |
| priorities | POSIX: larger number = more urgent; kw: 0 = most urgent. Map `sched_priority p` to `KW_PRIO_LOWEST - p`. | |
| return values | `pthread_*`: 0 or the error number, never errno [V S8] | |

Where the objects live: two variants, both measured.

| | Handles (**recommended**) | Embedded |
|---|---|---|
| Types in the module | `pthread_mutex_t`, `pthread_cond_t`, `sem_t`, `pthread_t` are 32-bit handles: exactly newlib's own typedefs, static initializer 0xFFFFFFFF | SDK headers replace `sys/_pthreadtypes.h`; `pthread_mutex_t` contains `kw_mutex_t` (32 bytes), `pthread_cond_t` 12, `sem_t` 28 |
| Object storage | module heap, created by `*_init` or on first use of a statically initialised object | inside the module's own variable |
| Static initializer | handle value 0xFFFFFFFF, replaced on first use (allocation, then a compare under an interrupt lock because two threads may meet there) | all-zero must mean "not yet initialised" because a zeroed kernel object is invalid (2.8); same first-use check |
| RAM per object | mutex 4 + 40, condition 4 + 24, semaphore 4 + 40 (8-byte heap header, 8-byte rounding) | 32 / 12 / 28 |
| Code | M0 810, M3 766 bytes [P] | M0 636, M3 620 bytes [P] |
| Needs a module heap | yes | only for `pthread_create` |
| Kernel structure layout compiled into modules | **no** | **yes**: any change of `kw_mutex_t`, `kw_cond_t`, `kw_sem_t` breaks every module (the frame's hash/ABI tag would then refuse them) |
| With isolation ON | handles can name kernel-owned objects; same module binary | the kernel would link user-writable memory into its wait queues: not acceptable |
| Precedent | Zephyr (handles into static pools, first-use allocation) [V Z10] | FreeRTOS+POSIX, RT-Thread [V F1, R1] |

About 170 bytes more code buys independence from kernel structure layouts and a module format that does not change when
isolation is switched on. A fixed kernel-side pool as in Zephyr is not recommended here: it costs RAM whether or not any
module uses it.

`pthread_attr_*` setters: with newlib's 32-byte attribute structure they are trivial stores; put them in a small static
library of the SDK (about 10 bytes each in the module that uses them) or export three of them (`init`, `setstacksize`,
`setdetachstate`).

### 3.10 `exit()`

| Event | Effect |
|---|---|
| `main` returns `r` | as `exit(r)` [V S8] |
| `exit(status)` from any thread of the module | run `atexit` functions (optional tier); record the status; stop the module's other threads (3.3.6); close its descriptors; tell the loader the module has ended; end the calling thread. M0 62, M3 58 bytes without `atexit` [P]. |
| after that | the reaper (the loader, on its next call or from the system work queue) joins the threads and frees image, heap and stacks. The exiting thread cannot free the memory it is running on. |
| `pthread_exit` in the main thread | POSIX keeps the process alive until the last thread ends; simplest acceptable behaviour here: treat it as `exit(0)` and document it |
| fault in a module thread | the fault hook already can kill the thread; it must then start the same sequence for the whole module instead of leaving it "live" (2.8) |
| `abort()` | `exit(134)`-like fixed status; no signals exist |
| exit status | an `int` kept by the loader until it is reported, as today |

### 3.11 Isolation OFF and ON

**OFF (default).** A POSIX call is a plain call: call site -> the module's import veneer -> the firmware function. The
functions are ordinary C; the only things that exist "because of modules" are the export-table entries (8 bytes each) and
the owner byte.

**ON (`KW_CFG_USERSPACE`).** The same module file is loaded; the differences are all on the firmware side:

| Piece | What it does | Size |
|---|---|---|
| Two classes of export | *pure* functions (string/memory, `snprintf`, `strtol`, and thin compositions) run unprivileged straight from firmware text, which must be readable and executable for user mode (the Zephyr default [V Z5]); *gated* functions (everything that touches kernel state) are exported as the address of a trap stub | one MPU/PMP region for the firmware text |
| Trap stubs | one per gated function: `SVC #n` / `ecall` with the number in a register, then return | about 4 bytes each on Thumb ([M] encoding), 8 on RISC-V [E] |
| Entry | SVC handler reads the number through the stacked PC and the arguments from the stacked R0-R3 [V A1]; RISC-V: cause 8, arguments in a0-a3, saved PC + 4 [V RV1]. The service itself must run in thread context because it can block. | architecture layer, 300 to 600 bytes [E], not measured |
| Dispatch table | one word per gated function; a function without pointer arguments is entered directly | 4 bytes each [P] |
| Verification wrappers | check every pointer argument against the caller's module regions before calling the same function the OFF build exports | 38 to 86 bytes each, about 45 on average [P] |
| Range and string check | "inside the module's read-write block, or for reading also inside its image"; string check bounded by a maximum length and the region end | range check 62 bytes [P]; string check about 40 bytes (in the probe it is inlined into the `open` wrapper, 82 / 86 bytes) |
| `ioctl` | the command's direction and size fields say how many bytes at the argument are read or written, so one generic check serves every driver command (M0 46, M3 48 bytes [P]) | needs the encoding of 2.5.4 and argument structures without embedded pointers |
| Owner check on descriptors | a module can only use its own | M0 +12, M3 +28 bytes [P] |
| Kernel objects | handles (3.9) refer to objects in kernel-owned memory per module | 150 to 250 bytes [E] |

Rules that keep this correct:

- Check, then use, the **same** bytes: a second thread of the module can change memory between check and use. Strings
  (paths) are copied to the kernel side before use; data buffers of `read`/`write` are only written or read, never
  interpreted, so they need no copy. This is Zephyr's guidance [V Z5].
- Firmware-side `printf` must not call the kernel's `write` directly when it runs unprivileged: either `printf` is gated
  as a whole (the kernel then formats from user pointers: every `%s` argument needs a string check), or the format core
  runs unprivileged and calls the gated `write`. The second is simpler and safer.
- A failed check returns `-1` with `EFAULT`; killing the module instead is the stricter policy (Zephyr's default).
- ARMv7-M MPU regions are powers of two of at least 32 bytes [V A1]: the module's read-write block must be sized and
  aligned accordingly (or trimmed with sub-regions); RISC-V PMP offers top-of-range entries without that constraint
  [V RV1]. Whether a Cortex-M0 class core can offer isolation at all is [M] (2.7).

**How OFF stays at zero.**

1. One manifest drives everything: `name, internal symbol, class (pure / gated), argument kinds`. The generator emits the
   export table and, only with the option on, the stubs, the dispatch table and the verification wrappers. NuttX
   generates its proxies and stubs from a table [V X3], Zephyr from annotated prototypes [V Z5]; in both the
   single-address-space build calls the implementation directly.
2. No run-time "mode" variable and no function pointer indirection in the common code: the functions are identical in
   both builds; the wrappers are extra functions in a file that is not compiled when the option is off.
3. Module-visible types do not depend on the option (handles, 3.9), so modules are not rebuilt.
4. The size-budget check of the build compares the default image against a recorded number and fails if any symbol of
   the gate file or the trap handler is present.

Measured C part for 15 calls (6 of them with pointer arguments): M0 406, M3 418 bytes of code + 60 bytes of table [P].
Scaled to tiers 1 and 2 (about 45 gated calls, about 25 with pointers): wrappers about 1.1 KB, table 180, checks 100,
dispatch 40, stubs 180, object handling about 200, architecture part 300 to 600: **roughly 2.1 to 2.5 KB** [E].

### 3.12 Constants to freeze and headers the module SDK must ship

Freeze as the module ABI (all from 2.5, newlib 4.4.0):

- errno numbers of 2.5.1;
- `O_RDONLY` 0, `O_WRONLY` 1, `O_RDWR` 2, `O_APPEND` 0x0008, `O_CREAT` 0x0200, `O_TRUNC` 0x0400, `O_EXCL` 0x0800,
  `O_NONBLOCK` 0x4000 (others are accepted and ignored);
- `SEEK_SET` 0, `SEEK_CUR` 1, `SEEK_END` 2; `F_GETFL` 3, `F_SETFL` 4;
- `CLOCK_REALTIME` 1, `CLOCK_MONOTONIC` 4;
- `struct timespec` = 64-bit seconds at offset 0, 32-bit nanoseconds at offset 8, 16 bytes; `off_t` 32-bit;
- `struct stat` 88 bytes with `st_mode` at 4 and `st_size` at 16 (only if `stat`/`fstat` are offered);
- `S_IFCHR` 0020000, `S_IFDIR` 0040000, `S_IFREG` 0100000;
- handle types of 32 bits with 0xFFFFFFFF as static initializer;
- the ioctl encoding of 2.5.4 and one group letter per device class.

Two ways to provide headers:

| | A. Toolchain's newlib headers + additions | B. A complete SDK-owned set |
|---|---|---|
| Work | none for the standard headers; verified today (2.3.2) | about 15 small headers |
| Add | `semaphore.h`, `sys/ioctl.h`, `sys/dirent.h` (replacing the `#error` stub), device command headers; compile options `-D_POSIX_THREADS=1 -D_POSIX_TIMERS=1 -D_POSIX_MONOTONIC_CLOCK=200809L` (and `-D_UNIX98_THREAD_MUTEX_ATTRIBUTES=1` for mutex types) | everything |
| Traps | `stderr`/`stdout` -> `_impure_ptr`; `ctype.h` -> `_ctype_`; `assert` -> `__assert_func`; limits `OPEN_MAX` 64, `PATH_MAX` 1024, `NAME_MAX` 255 are wrong for this system; the headers declare hundreds of functions the firmware does not export (found only at link or load time) | none of these; the header set is exactly the exported set |
| Other C libraries / compilers (RISC-V toolchain unknown, picolibc flag numbers differ) | breaks silently | unaffected |

Recommendation: ship set B, value- and layout-compatible with newlib 4.4.0 so that A keeps working for a module that
deliberately links newlib-nano pieces. Minimal list:

| Header | Content | Tier |
|---|---|---|
| `errno.h` | numbers; `#define errno (*__errno())` | 1 |
| `fcntl.h` | `O_*`, `open`; later `fcntl`, `F_*` | 1 |
| `unistd.h` | `read write close lseek sleep usleep _exit`, `SEEK_*`, `STD*_FILENO`; later `unlink rmdir fsync isatty` | 1 |
| `sys/ioctl.h` | `ioctl`, `_IO`/`_IOR`/`_IOW`/`_IOWR`, the generic file commands | 1 |
| `kw/ioctl_<class>.h` (uart, i2c, spi, wdt, ...) | per-class command numbers and argument structures (fixed-width members, no pointers) | 1 |
| `stdio.h` | `printf vprintf snprintf vsnprintf puts putchar getchar`, `EOF`; later `dprintf`, `fprintf` on the three standard streams, `perror` | 1 |
| `string.h`, `stdlib.h` | the exported string/memory functions; `malloc free calloc exit`, `EXIT_*`; later `strtol strtoul atoi abort atexit realloc` | 1 |
| `time.h`, `sys/types.h` | `struct timespec`, `time_t`, `clockid_t`, `clock_gettime`, `nanosleep`, `CLOCK_*`; `ssize_t off_t mode_t` | 1 |
| `stddef.h stdint.h stdarg.h stdbool.h limits.h` | the compiler's own freestanding headers | 1 |
| `pthread.h`, `sched.h`, `semaphore.h` | handle types, initializers, the tier-2 functions | 2 |
| `sys/stat.h` | `struct stat`, `S_IF*`, `stat fstat mkdir` | 2 |
| `ctype.h` | inline range comparisons (no table) | 2 |
| `assert.h` | `assert` -> a small exported failure function taking a line number only, or nothing with `NDEBUG` | 2 |
| `dirent.h`, `poll.h`, `devctl.h` | optional tier | 3 |

### 3.13 Recommended API in three tiers

Sizes: firmware code + read-only data for Cortex-M3 / Cortex-M0, from 2.9 [P] unless marked [E]; "table" = 8 bytes per
exported name in the firmware's export table.

#### Tier 1: must (a C program that talks to devices and files)

| Group | Exported names | Bytes M3 / M0 |
|---|---|---|
| program | (entry `main(argc, argv)`, not an export), `exit`, `_exit` | 190 / 200 together with errno and heap wrappers; + about 100 for argument set-up [E] |
| descriptors | `open close read write lseek ioctl` | 702 / 708 |
| files | (no new names: littlefs behind the same calls) | 394 / 398; omit when files are not wanted |
| stdio | `printf vprintf snprintf vsnprintf puts putchar getchar` | 1,025 / 969 |
| string/memory | `memcpy memmove memset memcmp strlen strcmp strncmp strcpy strncpy strchr` | 0 (already in the firmware); 276 / 246 if written fresh in C |
| errno | `__errno` | (in "program") |
| time | `sleep usleep nanosleep clock_gettime` | 194 / 200 (+ the 64-bit division question, 3.8) |
| heap | `malloc free calloc` | (in "program") |
| table | 33 names | 264 |
| **Total** | | **about 2.9 KB / 2.8 KB**; about 1.45 KB without the stdio and file parts |

RAM: 148 bytes for the table (8 descriptors); 352 bytes for two file objects when files are enabled; 8 bytes at the top
of each thread stack; per running module about 32 bytes of bookkeeping plus the heap it asked for.

#### Tier 2: should (threads, names in the file system, conveniences)

| Group | Exported names | Bytes M3 / M0 |
|---|---|---|
| threads | `pthread_create pthread_join pthread_exit pthread_self pthread_detach sched_yield` | 774 / 818 for threads, mutex, condition variable and semaphore together (handles variant) |
| mutex | `pthread_mutex_init _lock _trylock _unlock _destroy` | |
| condition variable | `pthread_cond_init _wait _timedwait _signal _broadcast _destroy` | + 88 / 112 for absolute time-outs |
| semaphore | `sem_init sem_wait sem_trywait sem_timedwait sem_post sem_getvalue sem_destroy` | |
| attributes | `pthread_attr_init pthread_attr_setstacksize pthread_attr_setdetachstate` | about 60 [E] (or module-side) |
| file system by name | `unlink mkdir rmdir rename stat` | 164 / 168 |
| descriptor extras | `fstat fsync isatty fcntl` (`F_GETFL`/`F_SETFL` only) | 136 / 136 |
| stdlib/string | `strtol strtoul atoi strrchr memchr strnlen abort` | about 380 [E from `strtol` 152 / 148, the rest 14 to 28 each] |
| stdio | `dprintf vdprintf perror` (`fprintf` to the three streams as a header mapping) | about 70 |
| table | 46 names | 368 |
| **Total** | | **about 2.0 KB / 2.1 KB** |

RAM: nothing static. Per object, handle included: thread 184 bytes + stack (176 + heap header), mutex 44, condition 28, semaphore 44.

#### Tier 3: optional (each item separately selectable)

| Item | Bytes | Remark |
|---|---|---|
| `opendir readdir closedir` | 134 [P] | 136 bytes of module heap per open directory (128 + header) [P `out/sz_pth.c`] |
| `atexit` (4 slots) | 70 [P] | 20 bytes per module |
| `realloc` | about 80 [E] | needs a block-size accessor in the kernel heap |
| `dup dup2` | about 100 [E] | turns the in-use byte into a reference count |
| `poll` (or `select`) | 350 to 500 [E] | on `kw_poll`; each pollable driver must expose a poll signal through the reserved ioctl |
| `pthread_once`, thread-specific data (`pthread_key_*`, 4 keys) | about 40 + 150 [E] | |
| `pthread_mutex_timedlock`, `pthread_rwlock_*` | about 30 + 140 [E] | `kw_rwlock` exists |
| `mq_*` on `kw_msgq` | about 300 [E] | |
| `clock_settime`, `time`, `gettimeofday` | about 110 [E] | wall clock = monotonic + offset |
| `%lld` in `printf` | M0 +112, M3 +96 [P] | and the division helper on every number |
| `posix_devctl` (the POSIX.1-2024 form of `ioctl`) | about 30 [E] | explicit size argument |
| `getenv` (always NULL), `getpid`, `sysconf` | about 30 [E] | for ported code |
| floating-point `printf`, `scanf`, `qsort`, `getopt`, `setjmp`/`longjmp`, `strtok`, `rand` | 0 in the firmware | module links them from its C library (sizes in 2.3.3); pure functions, no kernel involvement |
| **All of the firmware items** | **about 1.6 to 1.9 KB** + about 220 bytes of table | |

#### Isolation ON, on top of the tiers in use

About 2.1 to 2.5 KB for tiers 1 + 2 (3.11) [E, C part measured]; **0 when OFF**.

### 3.14 Configuration knobs this layer needs

| Knob | Suggested default | Effect |
|---|---|---|
| `KW_CFG_POSIX` | on only when user modules are built | whole layer |
| `KW_CFG_POSIX_OPEN_MAX` | 8 | 16 bytes each |
| `KW_CFG_POSIX_FILES_MAX` | 2 (0 = devices only) | 168 bytes each; 0 drops the adapter (0.4 KB) |
| `KW_CFG_POSIX_STDIO` | on | 1.0 KB |
| `KW_CFG_POSIX_PRINTF_LL` | off | +0.1 KB |
| `KW_CFG_POSIX_THREADS`, `..._FS_NAMES` | off / off (tier 2) | 0.9 KB / 0.3 KB |
| `KW_CFG_POSIX_ARG_MAX`, `..._ARGC_MAX` | 64, 8 | main-stack bytes |
| `KW_CFG_PTHREAD_STACK_DEFAULT` | 768 (2,304 or more for threads that use files: 3.15 point 8) | |
| `KW_CFG_USERSPACE` | off | 3.11 |

### 3.15 Traps for the implementation

1. **Tag clash**: `struct kw_file` is the littlefs file object today (2.8); the driver-model notes propose the same tag
   for an open file.
2. **Three numberings meet in this layer**: newlib (module side), littlefs (open flags 1/2/3 and 0x100.., Linux error
   numbers) and the kw result codes. Translate in exactly one place each (2.5). A C library's precompiled `fopen` passes
   that library's own flag numbers to `open`: with picolibc three of them differ from newlib's (2.4).
3. **Hidden references** (2.3.2): `puts`/`putchar`/`fputs` from rewritten `printf` calls, `_impure_ptr` from
   `stdout`/`stderr`, `_ctype_` from `ctype.h`, `__assert_func`, `memcpy`/`memset` from structure copies, compiler helpers.
   Each becomes either an unresolved import or, if `-lc` is on the module's link line, a silent copy of library code
   (up to 28 to 37 KB for `printf` from full newlib).
4. **`-std=c11` hides the POSIX declarations** of newlib's headers (2.3.2); `_POSIX_C_SOURCE=200809L` additionally hides
   `usleep`.
5. **Embedded object types put kernel structure sizes into modules** (3.9). Handles do not.
6. **A zero-filled kernel object is not initialised** (2.8). Statically initialised POSIX objects need a first-use path
   that is safe when two threads arrive together.
7. **Killing a thread inside a driver** leaves the driver's mutex held for good (3.3.6). With isolation off, a wrong
   buffer pointer from a module faults inside the driver, with the same result.
8. **Stack depth**: a module thread that calls into littlefs needs 1.3 to 2.0 KB of its own stack
   [N `understand/footprint.md`]; with isolation off every driver also runs on the caller's stack. Default thread
   stacks sized for module code alone will overflow.
9. **64-bit arithmetic**: `KW_MS()` on a run-time value and the seconds/nanoseconds split of `clock_gettime` pull the
   64-bit division helper (2.8, 3.8). On Cortex-M0 `printf` also needs the 32-bit division helper for every digit.
10. **Console input** has two readers once a module calls `getchar()` while the shell runs (3.3.2).
11. **Module end states**: today an app that does not return from `main` is never reaped (2.8); `exit()`, kill and
    faults must all reach the loader.
12. **Isolation**: allocator and synchronisation objects must not place lists that privileged code walks into
    user-writable memory (3.6, 3.9); formatted output must reach `write` through the gate (3.11); the errno slot must
    be user-writable but its address must be derived from kernel-owned data (3.7).
13. **Global descriptor numbers**: with isolation off any module can use any open descriptor number; `close()` while
    another thread of the same module is blocked in `read()` on that descriptor is not protected unless the entry gets
    a reference count (Zephyr pays a mutex and a condition variable per entry for this [V Z8]). Either document it as an
    application error or add the count.
14. **Not POSIX-conformant**: limits are below the POSIX minimums (2.1), `ioctl` is not a POSIX.1-2024 interface,
    mutexes are always recursive, there are no signals, no processes, no `fork`. The documentation should say
    "POSIX-like".

---

## 4. Open questions / unverified items

### 4.1 Decisions for the design phase

1. **Name of the open-file structure**: `struct kw_file` is taken (2.8).
2. **Entry size** 16 or 12 bytes, and whether the table is global with an owner tag (recommended) or per module.
3. **Console input ownership** between the shell and a foreground module (3.3.2).
4. **Time-out convention** for a blocking `read` on a device: `-1`/`ETIMEDOUT` (proposed), `-1`/`EAGAIN`, or a count of 0
   as terminal drivers do with a read timer [M].
5. **Error detail for files**: accept the coarse set that `kw_fs` gives today, extend the kw codes, or let the adapter
   see littlefs's own codes (2.5.1).
6. **64-bit division** for `clock_gettime` (3.8).
7. **Deferred kill** (3.3.6, point 3): needs a small kernel change (kill request honoured at the POSIX boundary; blocking
   calls return when a kill is pending). Without it, killing a module can lock a device for good.
8. **Where file-system calls run**: on the caller's stack (1.3 to 2.0 KB needed on every thread that touches a file) or
   on one file-system worker thread that serves requests (one large stack in the system, about 200 bytes of code [E]).
9. **Relative paths**: reject or treat as absolute.
10. **Which kernel-native functions a user module may import** besides the POSIX names. Every one of them needs a gate
    when isolation is on; a short list keeps that cost down.
11. **`pthread_exit` in the main thread** and `exit` semantics for detached threads (3.10).
12. **Header strategy** A or B (3.12), and whether a module may link newlib-nano's stdio at all. If it may, the SDK must
    supply the stubs of 2.3.1 with newlib's errno convention and the lock hooks, and the three standard streams.

### 4.2 Not verified in a primary source this session

| Item | Status |
|---|---|
| IEEE Std 1003.13 (PSE51) text | not read; profile content is from Zephyr's table and POSIX Appendix E |
| Thumb `SVC` opcode value; Cortex-M0 lacking MPU and unprivileged level, Cortex-M0+ having them as options | [M]; the Arm document read is the Cortex-M4 guide |
| Variadic and fixed integer/pointer arguments using the same registers on AAPCS32 and RV32 ILP32 | [M]; NuttX's practice for `open` supports it for ARM only indirectly |
| `sem_*` returning -1 with errno; `memmove`/`memcmp` being emitted implicitly by GCC; termios read-timer behaviour; RISC-V thread pointer use | [M] |
| picolibc sizes | from its documentation, not measured (picolibc is not installed); `SEEK_*` and `F_OK`... values in picolibc not checked |
| newlib upstream master | not reachable; every newlib number is for 4.4.0 as shipped in Arm GNU Toolchain 13.3.Rel1. Re-check `sys/_default_fcntl.h` and `sys/errno.h` when the toolchain changes. |
| Zephyr: byte size of a descriptor entry, default of `CONFIG_ZVFS_OPEN_MAX`, the exact marker bit of POSIX handles, `kernel/errno.c` | not fetched |
| NuttX: that descriptors of a task group are closed when the group ends; RT-Thread: current default of `DFS_FD_MAX`; the last quarter of RT-Thread's POSIX page | not read |
| All web content | read through an extraction tool, not as raw pages (section 0). Numbers that were cross-checked locally: every newlib constant; the errno table against three sources. The Arm guide was read directly from the PDF text. |
| Prototype sizes | objects of unexecuted probe code; a real implementation with argument checks, the deferred-kill bookkeeping and locking in drivers will be somewhat larger. The architecture part of isolation and the import veneer sizes were not measured here. |
| RISC-V | nothing could be compiled (no compiler on the machine); all sizes are for Cortex-M0 and Cortex-M3. |

### 4.3 Looked for and not found

- A numeric value for any open flag or error number in POSIX: there is none (2.1).
- `semaphore.h`, `sys/ioctl.h`, `poll.h`, `mqueue.h` in the bare-metal newlib of the installed toolchain (2.3.2).
- An `ioctl` page in POSIX.1-2024 (2.1).
- A statement in the Zephyr documentation that the POSIX layer costs nothing when unused; the nearest verified statement
  is that every API is a direct call of its implementation when user mode is configured out [V Z5].
