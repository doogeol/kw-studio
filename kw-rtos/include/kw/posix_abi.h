/* Numbers, types and layouts that the firmware and user programs must agree on: those of newlib 4.4 for 32-bit Arm.
 * The standard headers in lib/posix/include define the standard names from these, kw/posix.h uses them as they are.
 *
 * A changed value breaks every program that exists. The const rules of the group posix (lib/posix/kw_posix_abi.c) put the
 * numbers into the export keys and the prototypes put the structures there, so such a program is refused when it is
 * loaded. tests/tools/test_posix_abi.py compares everything here with the headers of newlib.
 *
 * kw/kw_fs.h has other names for the flags of the file system itself: KW_FS_O_*, KW_FS_SEEK_*, struct kw_fs_dirent.
 * Their values differ from those here. */
#ifndef KW_POSIX_ABI_H
#define KW_POSIX_ABI_H

#include <stddef.h>
#include <stdint.h>
#include "kw/cpu_kind.h"

/* ---- open flags: second argument of open() ---- */
#define KW_O_RDONLY     0x0000  /* read only */
#define KW_O_WRONLY     0x0001  /* write only */
#define KW_O_RDWR       0x0002  /* read and write */
#define KW_O_ACCMODE    0x0003  /* mask of the three above; as a value no access mode at all */
#define KW_O_APPEND     0x0008  /* every write goes to the end of the file */
#define KW_O_CREAT      0x0200  /* create the file if it is missing */
#define KW_O_TRUNC      0x0400  /* cut the file to length 0 */
#define KW_O_EXCL       0x0800  /* with KW_O_CREAT: fail with EEXIST if the file exists */
#define KW_O_USER_MASK  0x0E0B  /* every bit that open() accepts */

/* ---- third argument of lseek() ---- */
#define KW_SEEK_SET     0       /* from the start of the file */
#define KW_SEEK_CUR     1       /* from the present position */
#define KW_SEEK_END     2       /* from the end */

/* ---- clocks. Both count the time since the system started: there is no wall clock ---- */
#define KW_CLOCK_REALTIME   1
#define KW_CLOCK_MONOTONIC  4

/* ---- st_mode of struct kw_stat: the type only, there are no permission bits ---- */
#define KW_S_IFMT       0170000 /* mask of the type */
#define KW_S_IFCHR      0020000 /* the console */
#define KW_S_IFDIR      0040000 /* a directory */
#define KW_S_IFREG      0100000 /* a file */

/* ---- d_type of struct kw_dirent ---- */
#define KW_DTYPE_DIR    4       /* a directory (DT_DIR) */
#define KW_DTYPE_REG    8       /* a file (DT_REG) */

/* ---- threads ---- */
#define KW_PTHREAD_CREATE_DETACHED 0
#define KW_PTHREAD_CREATE_JOINABLE 1
#define KW_PX_STATIC_INIT 0xFFFFFFFFu   /* PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER: created at first use */

#define KW_EXIT_ABORT   134     /* exit code of a program that called abort() */

/* ---- errno values; errno.h defines the names without KW_PX_ ---- */
#define KW_PX_EPERM         1
#define KW_PX_ENOENT        2
#define KW_PX_ESRCH         3
#define KW_PX_EINTR         4
#define KW_PX_EIO           5
#define KW_PX_ENXIO         6
#define KW_PX_E2BIG         7
#define KW_PX_ENOEXEC       8
#define KW_PX_EBADF         9
#define KW_PX_ECHILD        10
#define KW_PX_EAGAIN        11
#define KW_PX_ENOMEM        12
#define KW_PX_EACCES        13
#define KW_PX_EFAULT        14
#define KW_PX_EBUSY         16
#define KW_PX_EEXIST        17
#define KW_PX_EXDEV         18
#define KW_PX_ENODEV        19
#define KW_PX_ENOTDIR       20
#define KW_PX_EISDIR        21
#define KW_PX_EINVAL        22
#define KW_PX_ENFILE        23
#define KW_PX_EMFILE        24
#define KW_PX_ENOTTY        25
#define KW_PX_EFBIG         27
#define KW_PX_ENOSPC        28
#define KW_PX_ESPIPE        29
#define KW_PX_EROFS         30
#define KW_PX_EPIPE         32
#define KW_PX_EDOM          33
#define KW_PX_ERANGE        34
#define KW_PX_EDEADLK       45
#define KW_PX_ENOSYS        88
#define KW_PX_ENOTEMPTY     90
#define KW_PX_ENAMETOOLONG  91
#define KW_PX_ETIMEDOUT     116
#define KW_PX_ENOTSUP       134
#define KW_PX_EOVERFLOW     139
#define KW_PX_ECANCELED     140

/* ---- types ---- */
typedef int             kw_ssize_t;     /* ssize_t: a number of bytes, or -1 */
typedef long            kw_off_t;       /* off_t: a position in a file; 32 bits on a target */
typedef long long       kw_time_t;      /* time_t: seconds, 64 bits */
typedef unsigned long   kw_clockid_t;   /* clockid_t: KW_CLOCK_* */
typedef unsigned long   kw_useconds_t;  /* useconds_t: microseconds */
typedef unsigned long   kw_mode_t;      /* mode_t: KW_S_IF* */
typedef int             kw_pid_t;       /* pid_t: process slot, 0 = the firmware */
typedef uint32_t        kw_px_handle_t; /* pthread_t, pthread_mutex_t, pthread_cond_t, sem_t. 0 is never a valid handle */

/* On a target the tags are the standard ones, so that a prototype with `struct timespec *` in a standard header and the
 * firmware's own with `struct kw_timespec *` have the same type: the export step compares them. On the host they stay
 * apart from those of the host's C library, which a test may include beside this file. */
#if KW_CPU_KIND != KW_CPU_KIND_HOST
#define kw_timespec timespec
#define kw_stat     stat
#define kw_dirent   dirent
#endif

/* A time or a length of time. 16 bytes. */
struct kw_timespec {
    kw_time_t tv_sec;           /* seconds */
    long      tv_nsec;          /* nanoseconds, 0..999999999 */
};

/* What stat() and fstat() tell. 88 bytes on a target. st_mode, st_nlink and st_size are filled, all else is 0. */
struct kw_stat {
    short          st_dev;
    unsigned short st_ino;
    kw_mode_t      st_mode;     /* KW_S_IFREG, KW_S_IFDIR or KW_S_IFCHR */
    unsigned short st_nlink;    /* 1 */
    unsigned short st_uid, st_gid;
    short          st_rdev;
    kw_off_t       st_size;     /* bytes; 0 for the console */
    struct kw_timespec st_atim, st_mtim, st_ctim;
    long           st_blksize, st_blocks;
    long           st_spare4[2];
};

/* An entry of a directory. 72 bytes at an address that is a multiple of 4, on the host, too. newlib has no such structure
 * for bare metal: the layout is this layer's own. */
struct kw_dirent {
    uint32_t d_ino;             /* 0: the file system has no file numbers */
    uint8_t  d_type;            /* KW_DTYPE_REG or KW_DTYPE_DIR */
    char     d_name[64];        /* ends with a NUL */
};

/* DIR. Never defined: a DIR * is a small number that the firmware gave out. */
struct kw_px_dir;

/* pthread_attr_t: 32 bytes on a target. */
struct kw_pthread_attr {
    int   is_initialized;       /* 1 after pthread_attr_init() */
    void *stackaddr;            /* lowest address of the stack; must be set */
    int   stacksize;            /* bytes; must be set: at least 256, and at least KW_ARCH_STACK_MIN_WORDS x 4 + 48 of the
                                 * firmware (336 on a CPU kind with an FPU) */
    int   contentionscope, inheritsched, schedpolicy, schedparam;       /* not used */
    int   detachstate;          /* KW_PTHREAD_CREATE_JOINABLE or KW_PTHREAD_CREATE_DETACHED */
};

#endif /* KW_POSIX_ABI_H */
