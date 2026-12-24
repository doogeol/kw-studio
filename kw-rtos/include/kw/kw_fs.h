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

#include "kw/kw.h"

#if !KW_CFG_FS
#error "kw/kw_fs.h needs KW_CFG_FS=1"
#endif
#if !defined(LFS_NO_MALLOC) || !defined(LFS_THREADSAFE) || !defined(LFS_NO_ASSERT) || !defined(LFS_NO_DEBUG) || \
    !defined(LFS_NO_WARN) || !defined(LFS_NO_ERROR) || !defined(LFS_NAME_MAX)
#error "the littlefs options come from kw/kw_config.h: include it (or kw/kw.h) before lfs.h"
#endif
#if LFS_NAME_MAX != KW_CFG_FS_NAME_MAX
#error "LFS_NAME_MAX is not KW_CFG_FS_NAME_MAX: it is set by kw/kw_config.h only"
#endif
#include "lfs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Extra result codes. */
#define KW_ENOENT  (-11)    /* no such file or directory */
#define KW_ENOSPC  (-12)    /* no space left on the device */
#define KW_EIO     (-13)    /* device error or corrupted file system */

/* Open flags. */
#define KW_O_RDONLY LFS_O_RDONLY
#define KW_O_WRONLY LFS_O_WRONLY
#define KW_O_RDWR   LFS_O_RDWR
#define KW_O_CREAT  LFS_O_CREAT     /* create if missing */
#define KW_O_EXCL   LFS_O_EXCL      /* fail if it exists */
#define KW_O_TRUNC  LFS_O_TRUNC     /* empty the file */
#define KW_O_APPEND LFS_O_APPEND    /* every write goes to the end */

#define KW_SEEK_SET LFS_SEEK_SET
#define KW_SEEK_CUR LFS_SEEK_CUR
#define KW_SEEK_END LFS_SEEK_END

/* Storage driver. Functions return 0 on success. Offsets and sizes passed
 * in are multiples of read_size / prog_size. A block must be erased before
 * it is programmed; erased bytes read as 0xFF. */
typedef struct kw_blockdev {
    int (*read)(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size);
    int (*prog)(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size);
    int (*erase)(void *ctx, uint32_t block);
    int (*sync)(void *ctx);         /* may be NULL */
    void *ctx;
    uint32_t read_size, prog_size, block_size, block_count;
} kw_blockdev_t;

/* One mounted file system, supplied by the caller. The fields are private. */
typedef struct kw_fs {
    lfs_t lfs;
    struct lfs_config cfg;
    const kw_blockdev_t *dev;
    kw_mutex_t lock;
    uint8_t mounted;
    uint8_t read_buf[KW_CFG_FS_CACHE];
    uint8_t prog_buf[KW_CFG_FS_CACHE];
    uint8_t lookahead[KW_CFG_FS_LOOKAHEAD];
} kw_fs_t;

/* One open file, supplied by the caller; must stay valid until kw_fs_close(). The fields are private. */
typedef struct kw_file {
    lfs_file_t f;
    struct lfs_file_config cfg;
    kw_fs_t *fs;
    int flags;
    uint8_t buf[KW_CFG_FS_CACHE];
} kw_file_t;

/* One open directory, supplied by the caller. The fields are private. */
typedef struct kw_dir {
    lfs_dir_t d;
    kw_fs_t *fs;
} kw_dir_t;

/* What kw_fs_readdir() and kw_fs_stat() report. */
typedef struct kw_dirent {
    char name[LFS_NAME_MAX + 1];
    uint32_t size;              /* bytes; 0 for a directory */
    uint8_t is_dir;
} kw_dirent_t;

/* Every kw_fs_ function is for thread context only: it takes the mutex of the file system and waits for the
 * device. It returns KW_OK, unless stated otherwise, or a negative result: KW_EINVAL (bad argument, not mounted,
 * wrong kind of path), KW_ENOENT, KW_EEXIST, KW_ENOSPC, KW_EIO. */

/* Mount the device. With format_if_needed, an unformatted or unreadable
 * device is formatted (ERASING it) and mounted. `fs` and `dev` must stay valid until kw_fs_unmount(). */
int kw_fs_mount(kw_fs_t *fs, const kw_blockdev_t *dev, int format_if_needed);
/* Close all files first. */
int kw_fs_unmount(kw_fs_t *fs);
/* Write an empty file system: ERASES the device. `fs` is work space and must not be mounted. */
int kw_fs_format(kw_fs_t *fs, const kw_blockdev_t *dev);

/* Open a file. `flags`: KW_O_RDONLY, KW_O_WRONLY or KW_O_RDWR, with any of the other KW_O_ flags. */
int kw_fs_open(kw_fs_t *fs, kw_file_t *file, const char *path, int flags);
/* Data and size are committed to flash here; an unclosed file is lost. */
int kw_fs_close(kw_file_t *file);
/* The same commit, and the file stays open. */
int kw_fs_sync(kw_file_t *file);
/* Return the number of bytes transferred, or a negative error; KW_EPERM if the file was opened for the other
 * direction only. */
int kw_fs_read(kw_file_t *file, void *buf, uint32_t size);
int kw_fs_write(kw_file_t *file, const void *buf, uint32_t size);
/* Move the position to `off` bytes from `whence` (KW_SEEK_SET, _CUR or _END). Returns the new position. */
int kw_fs_seek(kw_file_t *file, int32_t off, int whence);
/* Returns the size in bytes. */
int kw_fs_size(kw_file_t *file);

/* Remove a file or an empty directory; KW_EBUSY if the directory is not empty. */
int kw_fs_remove(kw_fs_t *fs, const char *path);
/* Rename or move; a file `to` is replaced in one step. */
int kw_fs_rename(kw_fs_t *fs, const char *from, const char *to);
/* Make a directory; its parent must exist. */
int kw_fs_mkdir(kw_fs_t *fs, const char *path);
/* Name, size and kind of `path`; `out` may be NULL to ask only whether it exists. */
int kw_fs_stat(kw_fs_t *fs, const char *path, kw_dirent_t *out);

/* Open a directory for kw_fs_readdir(); close it with kw_fs_closedir(). */
int kw_fs_opendir(kw_fs_t *fs, kw_dir_t *dir, const char *path);
/* The next entry, without "." and "..". 1 = an entry was returned, 0 = end of directory, negative = error. */
int kw_fs_readdir(kw_dir_t *dir, kw_dirent_t *out);
/* Ends the use of `dir`. */
int kw_fs_closedir(kw_dir_t *dir);

/* Blocks in use and in total (block size is dev->block_size). Either pointer may be NULL. */
int kw_fs_usage(kw_fs_t *fs, uint32_t *used_blocks, uint32_t *total_blocks);

/* ---- convenience ------------------------------------------------------- */
/* Read / replace a whole small file. The write is atomic: after a power
 * cut the file holds either the old or the new content. kw_fs_read_file() returns the number of bytes read, at
 * most `max`. The file object is on the caller's stack: KW_CFG_FS_CACHE bytes and more. */
int kw_fs_read_file(kw_fs_t *fs, const char *path, void *buf, uint32_t max);
int kw_fs_write_file(kw_fs_t *fs, const char *path, const void *buf, uint32_t size);

/* ---- modules stored as files (needs subsys/module/kw_module.c) --------- */
/* insmod / run a .kwm file. */
int kw_fs_load_module(kw_fs_t *fs, const char *path, void *arg);
/* Load every *.kwm in a directory (e.g. at boot). Returns how many loaded. */
int kw_fs_load_modules(kw_fs_t *fs, const char *dir);

/* ---- shell commands (needs subsys/shell/kw_shell.c) -------------------- */
/* Adds ls, cat, rm, mv, mkdir, df, put and load to the shell. */
int kw_fs_shell_init(kw_fs_t *fs);

/* ---- drivers ----------------------------------------------------------- */
/* RAM disk: `mem` must hold block_size * block_count bytes. */
typedef struct kw_ramdisk {
    uint8_t *mem;
    kw_blockdev_t dev;          /* pass &dev to kw_fs_mount() */
} kw_ramdisk_t;
void kw_ramdisk_init(kw_ramdisk_t *rd, void *mem, uint32_t block_size,
                     uint32_t block_count);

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
/* Fill in select/xfer/ctx first. size_bytes == 0: take the size from the
 * JEDEC ID. KW_EIO if no flash answers. */
int kw_spinor_init(kw_spinor_t *nor, uint32_t size_bytes);

#ifdef __cplusplus
}
#endif
#endif /* KW_FS_H */
