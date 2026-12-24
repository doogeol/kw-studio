/* The contract between the firmware and user programs, checked by the compiler of every image with the POSIX layer: the
 * layouts of kw/posix_abi.h, and that each standard header declares a function as kw/posix.h does. No code, no data.
 *
 * Also the export lines that belong to no single function: the headers of the group posix and the numbers that programs
 * compile in. The numbers stand outside of every #if, because they are part of every key of the group: a program that does
 * not use an option must load into a firmware with it and into one without it. */
#include <stddef.h>
#include <kw/kw_export.h>
#include <kw/posix.h>
#include "assert.h"
#include "ctype.h"
#include "dirent.h"
#include "errno.h"
#include "fcntl.h"
#include "pthread.h"
#include "sched.h"
#include "semaphore.h"
#include "stdio.h"
#include <stdlib.h>
#include "sys/stat.h"
#include "sys/types.h"
#include "time.h"
#include "unistd.h"

KW_EXPORT_HEADER(posix, "kw/posix.h");
KW_EXPORT_HEADER(posix, "assert.h");
KW_EXPORT_HEADER(posix, "ctype.h");
KW_EXPORT_HEADER(posix, "errno.h");
KW_EXPORT_HEADER(posix, "fcntl.h");
KW_EXPORT_HEADER(posix, "inttypes.h");
KW_EXPORT_HEADER(posix, "stdio.h");
KW_EXPORT_HEADER(posix, "stdlib.h");
KW_EXPORT_HEADER(posix, "string.h");
KW_EXPORT_HEADER(posix, "sys/stat.h");
KW_EXPORT_HEADER(posix, "sys/types.h");
KW_EXPORT_HEADER(posix, "time.h");
KW_EXPORT_HEADER(posix, "unistd.h");
#if KW_CFG_POSIX_THREADS
KW_EXPORT_HEADER(posix, "pthread.h");
KW_EXPORT_HEADER(posix, "sched.h");
KW_EXPORT_HEADER(posix, "semaphore.h");
#endif
#if KW_CFG_POSIX_DIR
KW_EXPORT_HEADER(posix, "dirent.h");
#endif

KW_EXPORT_RULE(posix, "const KW_O_RDONLY KW_O_WRONLY KW_O_RDWR KW_O_ACCMODE KW_O_APPEND KW_O_CREAT KW_O_TRUNC KW_O_EXCL");
KW_EXPORT_RULE(posix, "const KW_SEEK_SET KW_SEEK_CUR KW_SEEK_END KW_CLOCK_REALTIME KW_CLOCK_MONOTONIC");
KW_EXPORT_RULE(posix, "const KW_S_IFMT KW_S_IFCHR KW_S_IFDIR KW_S_IFREG KW_DTYPE_DIR KW_DTYPE_REG");
KW_EXPORT_RULE(posix, "const KW_PTHREAD_CREATE_DETACHED KW_PTHREAD_CREATE_JOINABLE KW_PX_STATIC_INIT");
KW_EXPORT_RULE(posix, "const KW_PX_EPERM KW_PX_ENOENT KW_PX_ESRCH KW_PX_EINTR KW_PX_EIO KW_PX_ENXIO KW_PX_E2BIG KW_PX_ENOEXEC");
KW_EXPORT_RULE(posix, "const KW_PX_EBADF KW_PX_ECHILD KW_PX_EAGAIN KW_PX_ENOMEM KW_PX_EACCES KW_PX_EFAULT KW_PX_EBUSY");
KW_EXPORT_RULE(posix, "const KW_PX_EEXIST KW_PX_EXDEV KW_PX_ENODEV KW_PX_ENOTDIR KW_PX_EISDIR KW_PX_EINVAL KW_PX_ENFILE");
KW_EXPORT_RULE(posix, "const KW_PX_EMFILE KW_PX_ENOTTY KW_PX_EFBIG KW_PX_ENOSPC KW_PX_ESPIPE KW_PX_EROFS KW_PX_EPIPE");
KW_EXPORT_RULE(posix, "const KW_PX_EDOM KW_PX_ERANGE KW_PX_EDEADLK KW_PX_ENOSYS KW_PX_ENOTEMPTY KW_PX_ENAMETOOLONG");
KW_EXPORT_RULE(posix, "const KW_PX_ETIMEDOUT KW_PX_ENOTSUP KW_PX_EOVERFLOW KW_PX_ECANCELED");

/* ---- layouts ---- */
#define SIZE(type, bytes)       _Static_assert(sizeof(type) == (bytes), "size of " #type)
#define AT(type, member, place) _Static_assert(offsetof(type, member) == (place), "place of " #member " in " #type)

SIZE(ssize_t, 4);
SIZE(off_t, 4);
SIZE(time_t, 8);
SIZE(clockid_t, 4);
SIZE(useconds_t, 4);
SIZE(mode_t, 4);
SIZE(pid_t, 4);
SIZE(pthread_t, 4);
SIZE(sem_t, 4);
SIZE(struct timespec, 16);
AT(struct timespec, tv_nsec, 8);
SIZE(struct stat, 88);
AT(struct stat, st_mode, 4);
AT(struct stat, st_nlink, 8);
AT(struct stat, st_size, 16);
AT(struct stat, st_atim, 24);
AT(struct stat, st_mtim, 40);
AT(struct stat, st_ctim, 56);
AT(struct stat, st_blksize, 72);
SIZE(struct dirent, 72);
AT(struct dirent, d_type, 4);
AT(struct dirent, d_name, 5);
SIZE(pthread_attr_t, 32);
AT(pthread_attr_t, stackaddr, 4);
AT(pthread_attr_t, stacksize, 8);
AT(pthread_attr_t, detachstate, 28);
_Static_assert(KW_CFG_FS_NAME_MAX < sizeof(((struct dirent *)0)->d_name) || !KW_CFG_POSIX_DIR, "longest file name");

/* ---- prototypes. The export step compares the exports again, but not those with a va_list ---- */
#define SAME_AS(name, function) \
    _Static_assert(__builtin_types_compatible_p(__typeof__(name), __typeof__(function)), #name " is not declared as " #function)
#define SAME(name) SAME_AS(name, kw_posix_##name)

SAME(open);
SAME(close);
SAME(read);
SAME(write);
SAME(lseek);
SAME_AS(__errno, kw_posix_errno);
SAME(printf);
SAME(vprintf);
SAME(dprintf);
SAME(vdprintf);
SAME(snprintf);
SAME(vsnprintf);
SAME(puts);
SAME(putchar);
SAME(getchar);
SAME(clock_gettime);
SAME(nanosleep);
SAME(usleep);
SAME(sleep);
SAME(exit);
SAME_AS(_exit, kw_posix_exit);
SAME(abort);
SAME(getpid);
#if KW_CFG_POSIX_FILES > 0
SAME(unlink);
SAME(stat);
#endif
#if KW_CFG_POSIX_TIER2
SAME(perror);
SAME(fsync);
SAME(fstat);
SAME(isatty);
#if KW_CFG_POSIX_FILES > 0
SAME(mkdir);
SAME(rmdir);
SAME(rename);
#endif
#endif
#if KW_CFG_POSIX_THREADS
SAME(pthread_create);
SAME(pthread_join);
SAME(pthread_exit);
SAME(pthread_self);
SAME(pthread_detach);
SAME(sched_yield);
SAME(pthread_mutex_init);
SAME(pthread_mutex_destroy);
SAME(pthread_mutex_lock);
SAME(pthread_mutex_trylock);
SAME(pthread_mutex_unlock);
SAME(pthread_cond_init);
SAME(pthread_cond_destroy);
SAME(pthread_cond_wait);
SAME(pthread_cond_timedwait);
SAME(pthread_cond_signal);
SAME(pthread_cond_broadcast);
SAME(sem_init);
SAME(sem_destroy);
SAME(sem_wait);
SAME(sem_trywait);
SAME(sem_timedwait);
SAME(sem_post);
SAME(sem_getvalue);
#endif
#if KW_CFG_POSIX_DIR
SAME(opendir);
SAME(closedir);
SAME_AS(kw_readdir, kw_posix_readdir);
#endif
