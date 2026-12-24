/* The calls of the POSIX layer under their firmware names. A user program calls them under the standard names, which the
 * headers in lib/posix/include declare (open() is kw_posix_open() and so on); firmware code may call the functions here.
 *
 * Rules for every call unless its comment says otherwise:
 * - Context: thread only. Never from an interrupt handler, with interrupts masked or with a spinlock held: a call that would
 *   have to wait there fails with EPERM, and errno of a handler is that of the interrupted thread.
 * - Failure: the result is -1 and errno of the calling thread holds the reason (KW_PX_E* of kw/posix_abi.h; written here
 *   without KW_PX_). Nothing ever sets errno to 0.
 * - A descriptor belongs to the process of the thread that opened it: a program, or 0 = the firmware. For the threads of any
 *   other process the number is EBADF. 0, 1 and 2, the console, are shared by everybody.
 * - A thread made with the native kw_thread_create() is a firmware thread (process 0), also when a program made it. Threads
 *   of a program are made with pthread_create().
 * - A pointer to a structure or to a handle is a multiple of 4.
 * - Several threads may use one file: one after the other, and they share its position. A close() beside a read() of the same
 *   number is a race inside one process, which that process has to avoid.
 * EFAULT, a pointer to memory that is not the program's, exists only with KW_CFG_USERSPACE=1. */
#ifndef KW_POSIX_H
#define KW_POSIX_H

#include <stdarg.h>
#include <kw/kw_config.h>
#include <kw/posix_abi.h>

#ifdef __cplusplus
extern "C" {
#endif

struct kw_device;

/* ---- set-up by the firmware ------------------------------------------------------------------------ */
/* Put descriptors 0, 1 and 2 on the console of the board (/chosen/stdout-path of the devicetree) and mark every file slot
 * free. Call it once, from the first thread, after kw_dev_init(1). KW_OK: nothing is started, a port receives from its
 * probe() on, and what arrived before the first read is delivered.
 * On a board without a console 0, 1 and 2 are the null device: a write returns its length, a read returns 0. On a console
 * whose probe() failed, or whose loadable driver is not there, a write returns its length and a read ENODEV; both work as
 * soon as the driver is there.
 * "\n" is sent as CR LF. A CR that is read arrives as "\n". Nothing is echoed. */
int kw_posix_init(void);

/* Put descriptors 0, 1 and 2 on another serial device, or on the null device (dev == NULL). KW_OK; KW_ENODEV: dev is not
 * ready, and the old console stays. Thread, not while another thread is inside a call on 0, 1 or 2. */
int kw_posix_console(const struct kw_device *dev);

/* Paths are files of the file system that the firmware named with kw_fs_set_root() of kw/kw_fs.h. Without one every path is
 * ENOENT. */

/* ---- descriptors: fcntl.h, unistd.h, sys/stat.h ---------------------------------------------------- */
/* Open a file of the root file system. "a/b" and "/a/b" are the same file; a device has no path.
 *   flags  one of KW_O_RDONLY, KW_O_WRONLY, KW_O_RDWR, with any of KW_O_CREAT, KW_O_EXCL, KW_O_TRUNC, KW_O_APPEND
 * A third argument (mode) is ignored. Returns the lowest free descriptor, 3 or more.
 * EINVAL flags; ENOENT no such file, empty path, no file system; ENFILE no free slot (the slots are shared by the whole
 * system); EEXIST; ENOSPC; EIO; ENAMETOOLONG with KW_CFG_USERSPACE=1: the path does not fit into the copy that the firmware
 * makes of it. */
int kw_posix_open(const char *path, int flags, ...);

/* Close a file and give the descriptor back. Waits for a thread that is inside a call on it. The data of a file may reach
 * the medium only here, so this can fail (ENOSPC, EIO) and may block. On 0, 1, 2: returns 0 and does nothing. EBADF. */
int kw_posix_close(int fd);

/* Read up to len bytes. Returns the number read, or 0 at the end of a file or when len is 0 (buf is not touched then). A
 * file fills buf unless it ends; the console waits for at least one byte.
 * EBADF, also for a file opened write-only; ENODEV the console was stopped; EIO; EFAULT. */
kw_ssize_t kw_posix_read(int fd, void *buf, size_t len);

/* Write len bytes. Returns the number written; for the console always len, also while its port is suspended or failed and
 * nothing is sent. EBADF, also for a file opened read-only; ENOSPC; EIO; EFAULT. */
kw_ssize_t kw_posix_write(int fd, const void *buf, size_t len);

/* Set the position of the next read or write to `off` bytes from `whence` (KW_SEEK_SET, KW_SEEK_CUR, KW_SEEK_END). Returns
 * the new position from the start. EINVAL whence, or a position before the start; ESPIPE on 0, 1, 2; EBADF. */
kw_off_t kw_posix_lseek(int fd, kw_off_t off, int whence);

#if KW_CFG_POSIX_TIER2
/* Bring all written data of a file to the medium. 0; EBADF; EINVAL on 0, 1, 2; EIO; ENOSPC. */
int kw_posix_fsync(int fd);

/* Describe an open descriptor in *st. 0; EBADF; EFAULT. */
int kw_posix_fstat(int fd, struct kw_stat *st);

/* 1 for 0, 1, 2 when there is a console, else 0 with errno ENOTTY or EBADF. */
int kw_posix_isatty(int fd);
#endif

#if KW_CFG_POSIX_FILES > 0
/* Remove a file or an empty directory. 0; ENOENT; EBUSY the directory is not empty; EINVAL; EIO. */
int kw_posix_unlink(const char *path);

/* Describe a file or a directory in *st. 0; ENOENT; EIO; EFAULT. */
int kw_posix_stat(const char *path, struct kw_stat *st);
#endif

#if KW_CFG_POSIX_TIER2 && KW_CFG_POSIX_FILES > 0
/* Make a directory. mode is ignored. 0; EEXIST; ENOENT a directory of the path is missing; ENOSPC; EIO. */
int kw_posix_mkdir(const char *path, kw_mode_t mode);

/* As kw_posix_unlink(). */
int kw_posix_rmdir(const char *path);

/* Give a file or directory another path; a file that has it already is replaced. 0; ENOENT; EBUSY; ENOSPC; EIO. */
int kw_posix_rename(const char *from, const char *to);
#endif

/* ---- errno.h --------------------------------------------------------------------------------------- */
/* Address of errno of the calling thread. Never fails. Programs reach it through the macro errno and __errno(). */
int *kw_posix_errno(void);

/* ---- stdio.h: the conversions and their limits are those of kw_vfmt() in kw/fmt.h ------------------- */
/* Format to descriptor fd, in pieces of 32 bytes: output of two threads can mix at their borders. Returns the number of
 * characters written, or -1 with the errno of the write that failed. */
int kw_posix_vdprintf(int fd, const char *fmt, va_list ap) __attribute__((format(printf, 2, 0)));
int kw_posix_dprintf(int fd, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/* The same to descriptor 1. */
int kw_posix_vprintf(const char *fmt, va_list ap) __attribute__((format(printf, 1, 0)));
int kw_posix_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Format into buf: at most size - 1 characters and a NUL; with size 0 nothing is stored. Returns the length that the whole
 * text has. Never fails. Any context with about 190 bytes of free stack; a handler of the small profile has less. */
int kw_posix_vsnprintf(char *buf, size_t size, const char *fmt, va_list ap) __attribute__((format(printf, 3, 0)));
int kw_posix_snprintf(char *buf, size_t size, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

/* Write s and "\n" to descriptor 1. 0 or more, or -1 (EOF). */
int kw_posix_puts(const char *s);

/* Write one byte, (unsigned char)c, to descriptor 1. Returns that byte, or -1 (EOF). */
int kw_posix_putchar(int c);

/* Read one byte from descriptor 0; waits for it. 0..255, or -1 (EOF) at the end or on an error. */
int kw_posix_getchar(void);

#if KW_CFG_POSIX_TIER2
/* Write "<s>: error <errno>\n" to descriptor 2. The firmware holds no texts of messages. */
void kw_posix_perror(const char *s);
#endif

/* ---- time.h, unistd.h ------------------------------------------------------------------------------ */
/* Time since the system started, in *ts. clock: KW_CLOCK_MONOTONIC or KW_CLOCK_REALTIME, which are the same here. The
 * resolution is that of kw_time_us(): one tick, unless the chip has a finer clock. 0; EINVAL clock; EFAULT. */
int kw_posix_clock_gettime(kw_clockid_t clock, struct kw_timespec *ts);

/* Sleep at least the time *req: it is rounded up to ticks and one tick is added. No sleep is ever interrupted, so *rem
 * becomes 0 if rem is not NULL. 0; EINVAL tv_sec below 0 or tv_nsec outside 0..999999999; EFAULT. */
int kw_posix_nanosleep(const struct kw_timespec *req, struct kw_timespec *rem);

/* Sleep at least us microseconds; every value is allowed. 0. */
int kw_posix_usleep(kw_useconds_t us);

/* Sleep at least that many seconds. 0. */
unsigned kw_posix_sleep(unsigned seconds);

/* ---- stdlib.h, unistd.h ---------------------------------------------------------------------------- */
/* End the calling program. A program without threads of pthread_create() closes its files, then kw_mod_exit(code): the code is
 * what kw_mod_wait() and the shell command lsmod report. In a thread made by pthread_create(), and in a firmware thread, it
 * ends that thread only. No return. */
void kw_posix_exit(int code) __attribute__((noreturn));

/* kw_posix_exit(KW_EXIT_ABORT). */
void kw_posix_abort(void) __attribute__((noreturn));

/* Process slot of the caller: 1 or more in a program, 0 in a firmware thread. Never fails. */
kw_pid_t kw_posix_getpid(void);

#if KW_CFG_MODULES
/* ---- for the module loader ------------------------------------------------------------------------- */
/* Reserve a process slot for the program whose block of memory starts at base, and clear its record. Returns the slot, 1 or
 * more; KW_ENOMEM (negative) when all are taken. */
int kw_posix_proc_start(const void *base);

/* First statement of the main thread of a program: makes the caller a thread of that process. */
void kw_posix_proc_enter(const void *base);

/* Clean up behind the program in the block [lo, hi); called in every pass of an unload. Aborts the threads that the program
 * made with pthread_create() and that hold no kernel mutex. While a thread of the program lives, nothing is closed and the
 * result is the number of these threads plus that of the busy file slots. Once none is left, every file is closed, all slots
 * and objects are free and the result is 0. It is 0 for a block that is no program: a driver module closes in its exit
 * function what it opened.
 * Does not wait for threads, but closing a file can wait for the file system and write to the medium: with
 * KW_CFG_POSIX_FILES > 0 the calling thread needs the 2304 bytes of stack that every user of files needs, and
 * KW_CFG_MOD_KILL_WAIT_MS does not bound the call. */
uint32_t kw_posix_purge(uintptr_t lo, uintptr_t hi);
#endif

#if KW_CFG_POSIX_THREADS
/* ---- pthread.h, sched.h, semaphore.h ---------------------------------------------------------------
 * The pthread functions return 0 or an error NUMBER and leave errno alone; the sem functions return -1 and set errno. */
/* Start fn(arg) in a new thread of the caller's process, with the priority of the caller, on the stack that *attr names.
 * *th = its handle. EINVAL attr is NULL or not initialised, its stack is missing or too small (struct kw_pthread_attr);
 * EAGAIN no free thread object; EPERM the caller is no thread of a program; EFAULT. */
int kw_posix_pthread_create(kw_px_handle_t *th, const struct kw_pthread_attr *attr, void *(*fn)(void *), void *arg);

/* Wait until a joinable thread has ended; *ret, if ret is not NULL, = what it returned or gave to pthread_exit(). Its stack
 * may be used again afterwards. ESRCH no such thread in this process; EINVAL it is detached; EDEADLK it is the caller. */
int kw_posix_pthread_join(kw_px_handle_t th, void **ret);

/* End the calling thread. In the main thread of a program: kw_posix_exit(0). No return. */
void kw_posix_pthread_exit(void *ret) __attribute__((noreturn));

/* Handle of the caller; 0 in the main thread of a program and in a firmware thread. */
kw_px_handle_t kw_posix_pthread_self(void);

/* Nobody will join this thread: its object is free as soon as it ends. 0; ESRCH; EINVAL it is detached already. */
int kw_posix_pthread_detach(kw_px_handle_t th);

/* Let another thread of the same priority run. 0. */
int kw_posix_sched_yield(void);

/* A mutex is not recursive, does not check who unlocks it and lends no priority. One with the value KW_PX_STATIC_INIT is
 * created by its first lock or trylock, which then can return EAGAIN. Every call: EINVAL not a mutex of this process.
 * init: attr must be NULL. 0; EAGAIN no free object. */
int kw_posix_pthread_mutex_init(kw_px_handle_t *m, const void *attr);
/* 0; EBUSY it is locked. */
int kw_posix_pthread_mutex_destroy(kw_px_handle_t *m);
/* Waits until the mutex is free and takes it. 0. */
int kw_posix_pthread_mutex_lock(kw_px_handle_t *m);
/* 0; EBUSY it is locked. */
int kw_posix_pthread_mutex_trylock(kw_px_handle_t *m);
/* 0; EPERM it is not locked. */
int kw_posix_pthread_mutex_unlock(kw_px_handle_t *m);

/* Condition variable. Every call: EINVAL not a condition, or not a mutex, of this process.
 * init: attr must be NULL. 0; EAGAIN no free object. */
int kw_posix_pthread_cond_init(kw_px_handle_t *c, const void *attr);
/* 0; EBUSY threads wait on it. */
int kw_posix_pthread_cond_destroy(kw_px_handle_t *c);
/* Unlocks m, waits for a signal and locks m again. 0. It may return without a signal: call it in a loop that tests the
 * condition. */
int kw_posix_pthread_cond_wait(kw_px_handle_t *c, kw_px_handle_t *m);
/* The same until the time *abs of KW_CLOCK_REALTIME. 0; ETIMEDOUT that time has passed. m is locked in both cases.
 * EINVAL abs. */
int kw_posix_pthread_cond_timedwait(kw_px_handle_t *c, kw_px_handle_t *m, const struct kw_timespec *abs);
/* Wake one waiter. 0, also when nobody waits. */
int kw_posix_pthread_cond_signal(kw_px_handle_t *c);
/* Wake all waiters. 0, also when nobody waits. */
int kw_posix_pthread_cond_broadcast(kw_px_handle_t *c);

/* Counting semaphore of one process; pshared is ignored. Every call: EINVAL not a semaphore of this process.
 * init: value at most 0x7FFFFFFF. 0; ENOSPC no free object; EINVAL value. */
int kw_posix_sem_init(kw_px_handle_t *s, int pshared, unsigned value);
/* 0, and the object is free again. Threads that still wait on it are not woken: they wait until the program ends. */
int kw_posix_sem_destroy(kw_px_handle_t *s);
/* Waits until the count is above 0 and takes 1 from it. 0. */
int kw_posix_sem_wait(kw_px_handle_t *s);
/* 0; EAGAIN the count is 0. */
int kw_posix_sem_trywait(kw_px_handle_t *s);
/* As sem_wait() until the time *abs of KW_CLOCK_REALTIME. 0; ETIMEDOUT; EINVAL abs. */
int kw_posix_sem_timedwait(kw_px_handle_t *s, const struct kw_timespec *abs);
/* Adds 1 to the count. 0; EOVERFLOW. */
int kw_posix_sem_post(kw_px_handle_t *s);
/* *value = the count. 0. */
int kw_posix_sem_getvalue(kw_px_handle_t *s, int *value);
#endif

#if KW_CFG_POSIX_DIR
/* ---- dirent.h -------------------------------------------------------------------------------------- */
/* Open a directory of the root file system. Returns a handle, or NULL with ENOENT, ENFILE (all directory objects are in
 * use) or EIO. */
struct kw_px_dir *kw_posix_opendir(const char *path);

/* The next entry in *out; "." and ".." are left out. 1: *out is filled; 0: there are no more; -1: EBADF, EIO, EFAULT.
 * Programs call it as kw_readdir(), or through the inline function readdir() of dirent.h. */
int kw_posix_readdir(struct kw_px_dir *dir, struct kw_dirent *out);

/* Close a directory. 0; EBADF. */
int kw_posix_closedir(struct kw_px_dir *dir);
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_POSIX_H */
