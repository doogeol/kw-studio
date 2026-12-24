/* kw-rtos file system: littlefs (third_party/littlefs) behind a small,
 * thread-safe API with no dynamic allocation.
 *
 * littlefs gives power-loss resilience (a file is either the old or the new
 * version after a reset) and wear leveling on NOR/NAND flash.
 *
 * littlefs and every file that includes this header must see the same littlefs options, because
 * they change struct layouts. The options come from kw/kw_config.h, which the build forces into every
 * translation unit, lfs.c included. */
#ifndef KW_FS_H
#define KW_FS_H

#include "kw/blockdev.h"               /* kw_blockdev_t, the RAM disk */
#include "kw/kw.h"

#if !KW_CFG_FS
#error "kw/kw_fs.h needs KW_CFG_FS=1"
#endif
#if !defined(LFS_NO_MALLOC) || !defined(LFS_NO_ASSERT) || !defined(LFS_NO_DEBUG) || !defined(LFS_NO_WARN) || \
    !defined(LFS_NO_ERROR) || !defined(LFS_NAME_MAX)
#error "the littlefs options come from kw/kw_config.h: include it (or kw/kw.h) before lfs.h"
#endif
#if LFS_NAME_MAX != KW_CFG_FS_NAME_MAX
#error "LFS_NAME_MAX is not KW_CFG_FS_NAME_MAX: it is set by kw/kw_config.h only"
#endif
#ifdef LFS_THREADSAFE
#error "LFS_THREADSAFE: kw_fs.c takes the mutex itself and gives littlefs no lock functions"
#endif
#include "lfs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Flags of kw_fs_open(): one of the first three, with any of the others. They are not the numbers of <fcntl.h>, where
 * reading only is 0; here a call without an access mode is refused. */
#define KW_FS_O_RDONLY LFS_O_RDONLY     /* read only */
#define KW_FS_O_WRONLY LFS_O_WRONLY     /* write only */
#define KW_FS_O_RDWR   LFS_O_RDWR       /* read and write */
#define KW_FS_O_CREAT  LFS_O_CREAT      /* create the file if it is missing */
#define KW_FS_O_EXCL   LFS_O_EXCL       /* KW_EEXIST if the file exists */
#define KW_FS_O_TRUNC  LFS_O_TRUNC      /* empty the file */
#define KW_FS_O_APPEND LFS_O_APPEND     /* every write goes to the end */

/* What the offset of kw_fs_seek() is counted from: the start of the file, the position, the end of the file. */
#define KW_FS_SEEK_SET LFS_SEEK_SET
#define KW_FS_SEEK_CUR LFS_SEEK_CUR
#define KW_FS_SEEK_END LFS_SEEK_END

/* One file system, supplied by the caller. The fields are private. */
typedef struct kw_fs {
    lfs_t lfs;
    struct lfs_config cfg;
    const kw_blockdev_t *dev;
    struct kw_fs *next;         /* list of the mounted file systems */
    struct kw_file *files;      /* what is open, linked by `next` of the objects */
    struct kw_dir *dirs;
    kw_mutex_t lock;
    uint8_t mounted;
    uint8_t read_buf[KW_CFG_FS_CACHE];
    uint8_t prog_buf[KW_CFG_FS_CACHE];
    uint8_t lookahead[KW_CFG_FS_LOOKAHEAD];
} kw_fs_t;

/* One file, supplied by the caller. It must stay where it is, and valid, until kw_fs_close(). A zeroed object is a file
 * that is not open. The fields are private. */
typedef struct kw_file {
    lfs_file_t f;
    struct lfs_file_config cfg;
    kw_fs_t *fs;                /* set by kw_fs_open() and kept: names the mutex for `open` */
    struct kw_file *next;
    uint8_t open;
    uint8_t buf[KW_CFG_FS_CACHE];
} kw_file_t;

/* One directory that is being read, supplied by the caller, with the same rules until kw_fs_closedir(). The fields are
 * private. */
typedef struct kw_dir {
    lfs_dir_t d;
    kw_fs_t *fs;
    struct kw_dir *next;
    uint8_t open;
} kw_dir_t;

/* What kw_fs_readdir() and kw_fs_stat() report. */
typedef struct kw_fs_dirent {
    char name[LFS_NAME_MAX + 1];    /* without the path, with a terminating 0 */
    uint32_t size;                  /* bytes; 0 for a directory */
    uint8_t is_dir;                 /* 1: a directory, 0: a file */
} kw_fs_dirent_t;

/* ---- rules for every kw_fs_ function that does not say otherwise --------
 * Thread context only: it takes the mutex of the file system, once per call, and waits for the device.
 *
 * Several threads may use one file system and also one file or directory: their calls take place one after the other,
 * and they share the position. A call that meets the kw_fs_close() of another thread either happens before it, whole,
 * or answers KW_EINVAL.
 *
 * Results: KW_OK, or a negative one:
 *   KW_EINVAL   a bad argument, a path that leads through a file, a name that is too long; the file system is not
 *               mounted; the file or directory is not open (never opened, closed already, ended by an unmount)
 *   KW_ENOENT   the file, or a directory of the path, does not exist
 *   KW_ENOSPC   the device is full
 *   KW_EIO      the device reports an error, or its contents are damaged
 *   KW_EISR     called in an interrupt handler
 * Paths are separated by '/' and start at the top directory, with or without a leading '/'. */

/* Mount the file system on `dev`.
 *   fs                 work space of the caller; its old contents do not matter. No other thread may use it meanwhile.
 *   dev                the storage; it and `fs` must stay valid until kw_fs_unmount()
 *   format_if_needed   non-zero: a device that cannot be mounted is formatted, which ERASES it, and mounted
 * If `fs` is mounted already, that mount ends as if the power had failed: nothing is written, and what was open on it
 * is not open any more. KW_EINVAL also for a device whose geometry does not fit KW_CFG_FS_CACHE. */
int kw_fs_mount(kw_fs_t *fs, const kw_blockdev_t *dev, int format_if_needed);

/* End the use of the device. Waits for a call that is in progress. Close all files first: one that is still open loses
 * what it has not committed, and further calls on it answer KW_EINVAL. `fs` may be reused when no other thread is in
 * or before a call on it; if it is the root file system, kw_fs_set_root() names another one, or NULL, before that. */
int kw_fs_unmount(kw_fs_t *fs);

/* Write an empty file system: ERASES the device. `fs` is work space and must not be mounted; mount it afterwards. */
int kw_fs_format(kw_fs_t *fs, const kw_blockdev_t *dev);

/* Name the root file system, the one that loadable modules and the POSIX functions use. Called by the code that mounts
 * it, after kw_fs_mount(); NULL: there is none, as at the start. It takes no lock and does not look at `fs`. Any
 * context. */
void kw_fs_set_root(kw_fs_t *fs);

/* The file system named by kw_fs_set_root(), or NULL. Calls on one that is not mounted answer KW_EINVAL. Any context. */
kw_fs_t *kw_fs_root(void);

/* Open the file `path`. `flags`: KW_FS_O_RDONLY, KW_FS_O_WRONLY or KW_FS_O_RDWR, with any of the other KW_FS_O_ flags.
 * After an error there is nothing to close. KW_EINVAL also for a directory and for flags without an access mode;
 * KW_EEXIST: see KW_FS_O_EXCL; KW_EBUSY: `file` is open on this file system already. One that is open on another file
 * system has to be closed first: that is not checked. */
int kw_fs_open(kw_fs_t *fs, kw_file_t *file, const char *path, int flags);

/* Write what is in the buffers, make data and size permanent, and end the use of `file`: what was written before this
 * call or kw_fs_sync() is not on the device until then. The file is closed also when the result is an error. */
int kw_fs_close(kw_file_t *file);

/* The same commit, and the file stays open. */
int kw_fs_sync(kw_file_t *file);

/* Transfer `size` bytes at the position and move it on. Return the number of bytes, which for kw_fs_read() is less than
 * `size` at the end of the file and 0 behind it, or a negative result; KW_EPERM: the file was opened for the other
 * direction only. */
int kw_fs_read(kw_file_t *file, void *buf, uint32_t size);
int kw_fs_write(kw_file_t *file, const void *buf, uint32_t size);

/* Move the position to `off` bytes from `whence` (KW_FS_SEEK_SET, KW_FS_SEEK_CUR or KW_FS_SEEK_END). Returns the new
 * position in bytes from the start, or a negative result; KW_EINVAL for one before the start. */
int kw_fs_seek(kw_file_t *file, int32_t off, int whence);

/* Returns the size of the file in bytes, with what has been written and not committed, or a negative result. */
int kw_fs_size(kw_file_t *file);

/* Remove a file or an empty directory; KW_EBUSY if the directory is not empty. */
int kw_fs_remove(kw_fs_t *fs, const char *path);

/* Rename or move; a file `to` is replaced in one step, so that at any time one of the two is there. */
int kw_fs_rename(kw_fs_t *fs, const char *from, const char *to);

/* Make a directory; its parent must exist. KW_EEXIST if the name is taken. */
int kw_fs_mkdir(kw_fs_t *fs, const char *path);

/* Name, size and kind of `path`; `out` may be NULL to ask only whether it exists. The size is the committed one. */
int kw_fs_stat(kw_fs_t *fs, const char *path, kw_fs_dirent_t *out);

/* Open the directory `path` for kw_fs_readdir(). After an error there is nothing to close. KW_EINVAL also for a file;
 * KW_EBUSY: `dir` is open on this file system already. */
int kw_fs_opendir(kw_fs_t *fs, kw_dir_t *dir, const char *path);

/* The next entry, without "." and "..". 1: `out` holds an entry, 0: end of the directory, negative: an error. */
int kw_fs_readdir(kw_dir_t *dir, kw_fs_dirent_t *out);

/* Ends the use of `dir`. */
int kw_fs_closedir(kw_dir_t *dir);

/* Blocks in use and in total (the size of a block is that of the device). Either pointer may be NULL. Looks at the whole
 * file system: the time grows with its contents. */
int kw_fs_usage(kw_fs_t *fs, uint32_t *used_blocks, uint32_t *total_blocks);

/* Close every file and directory, on every mounted file system, whose object starts at an address in lo to hi - 1, as
 * kw_fs_close() and kw_fs_closedir() do: what was written is committed. For the unload of a module, before its memory
 * is freed: the file system would follow its lists into that memory. No thread may be using the objects any more. Files
 * whose close reported an error are closed and counted as well. Returns the number of objects closed; 0 in an interrupt
 * handler, which has closed nothing. */
uint32_t kw_fs_purge(uintptr_t lo, uintptr_t hi);

/* ---- convenience ------------------------------------------------------- */
/* Read a whole small file: at most `max` bytes. Returns their number or a negative result. The file object is on the
 * caller's stack: KW_CFG_FS_CACHE bytes and more, for both functions. */
int kw_fs_read_file(kw_fs_t *fs, const char *path, void *buf, uint32_t max);

/* Create or replace a whole small file with `size` bytes. After a power cut it holds either the old or the new
 * content. */
int kw_fs_write_file(kw_fs_t *fs, const char *path, const void *buf, uint32_t size);

/* ---- modules stored as files (needs subsys/module/kw_module.c) --------- */
/* Load the .kwm file `path`: a driver module is started, a program is run in a thread of its own. `arg` goes to its
 * entry function. KW_OK, or the result of the file system or of the module loader (kw/kw_module.h). */
int kw_fs_load_module(kw_fs_t *fs, const char *path, void *arg);

/* Load every *.kwm in the directory `dir`, without argument (e.g. at boot). Returns how many were loaded, or a negative
 * result if the directory cannot be opened. */
int kw_fs_load_modules(kw_fs_t *fs, const char *dir);

/* ---- shell commands (needs subsys/shell/kw_shell.c) -------------------- */
/* Adds ls, cat, rm, mv, mkdir, df, put and load to the shell. They work on `fs`; a second call names another file
 * system. KW_OK, or KW_EINVAL for NULL. Thread context, or before the scheduler starts. */
int kw_fs_shell_init(kw_fs_t *fs);

/* ---- drivers ----------------------------------------------------------- */
/* JEDEC SPI NOR flash (3-byte addresses, up to 16 MiB, 4 KiB sectors). */
typedef struct kw_spinor {
    /* Drive chip select: on = 1 asserts (low), 0 releases. */
    void (*select)(void *ctx, int on);
    /* Clock `len` bytes. tx == NULL sends 0xFF; rx == NULL discards. */
    void (*xfer)(void *ctx, const uint8_t *tx, uint8_t *rx, uint32_t len);
    /* Called while the chip is busy (erase ~50 ms, page program ~1 ms).
     * NULL = kw_thread_yield(). */
    void (*wait)(void *ctx);
    void *ctx;
    uint32_t size;              /* bytes; filled in by kw_spinor_init */
    uint8_t id[3];              /* JEDEC manufacturer, type, capacity */
    kw_blockdev_t dev;          /* pass &dev to kw_fs_mount() */
} kw_spinor_t;
/* Detect the chip and fill in `nor->dev`. Set select, xfer, wait and ctx first; `nor` must stay valid while its device
 * is in use.
 *   size_bytes   size of the chip, a multiple of 4 KiB up to 16 MiB; 0: take it from the JEDEC ID
 * KW_OK; KW_EIO if no flash answers or it stays busy; KW_EINVAL for a size that is out of range or, with 0, not told by
 * the chip. Thread context. */
int kw_spinor_init(kw_spinor_t *nor, uint32_t size_bytes);

#ifdef __cplusplus
}
#endif
#endif /* KW_FS_H */
