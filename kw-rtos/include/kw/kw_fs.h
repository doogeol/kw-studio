/* kw-rtos file system: littlefs (third_party/littlefs) behind a small,
 * thread-safe API with no dynamic allocation.
 *
 * littlefs gives power-loss resilience (a file is either the old or the new
 * version after a reset) and wear leveling on NOR/NAND flash.
 *
 * Every file that includes this header, and lfs.c itself, must be compiled
 * with the same littlefs options. Use the LFS_DEFS from the Makefile:
 *   -DLFS_NO_MALLOC -DLFS_THREADSAFE -DLFS_NO_ASSERT -DLFS_NO_DEBUG
 *   -DLFS_NO_WARN -DLFS_NO_ERROR -DLFS_NAME_MAX=63 */
#ifndef KW_FS_H
#define KW_FS_H

#include "kw/kw.h"
#include "lfs.h"

#if !defined(LFS_THREADSAFE) || !defined(LFS_NO_MALLOC)
#error "compile with the LFS_DEFS options listed in kw/kw_fs.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Bytes of cache per file system (x2) and per open file. Must divide the
 * block size and be a multiple of the device's read and program sizes. */
#ifndef KW_CFG_FS_CACHE
#define KW_CFG_FS_CACHE 64
#endif
/* Free-block lookahead bitmap, bytes (multiple of 8). */
#ifndef KW_CFG_FS_LOOKAHEAD
#define KW_CFG_FS_LOOKAHEAD 16
#endif
/* Erase cycles before littlefs moves metadata to another block. */
#ifndef KW_CFG_FS_BLOCK_CYCLES
#define KW_CFG_FS_BLOCK_CYCLES 500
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

typedef struct kw_file {
    lfs_file_t f;
    struct lfs_file_config cfg;
    kw_fs_t *fs;
    int flags;
    uint8_t buf[KW_CFG_FS_CACHE];
} kw_file_t;

typedef struct kw_dir {
    lfs_dir_t d;
    kw_fs_t *fs;
} kw_dir_t;

typedef struct kw_dirent {
    char name[LFS_NAME_MAX + 1];
    uint32_t size;
    uint8_t is_dir;
} kw_dirent_t;

/* Mount the device. With format_if_needed, an unformatted or unreadable
 * device is formatted (ERASING it) and mounted. Thread context. */
int kw_fs_mount(kw_fs_t *fs, const kw_blockdev_t *dev, int format_if_needed);
int kw_fs_unmount(kw_fs_t *fs);
int kw_fs_format(kw_fs_t *fs, const kw_blockdev_t *dev);

int kw_fs_open(kw_fs_t *fs, kw_file_t *file, const char *path, int flags);
/* Data and size are committed to flash here; an unclosed file is lost. */
int kw_fs_close(kw_file_t *file);
int kw_fs_sync(kw_file_t *file);
/* Return the number of bytes transferred, or a negative error. */
int kw_fs_read(kw_file_t *file, void *buf, uint32_t size);
int kw_fs_write(kw_file_t *file, const void *buf, uint32_t size);
int kw_fs_seek(kw_file_t *file, int32_t off, int whence);
int kw_fs_size(kw_file_t *file);

int kw_fs_remove(kw_fs_t *fs, const char *path);    /* file or empty directory */
int kw_fs_rename(kw_fs_t *fs, const char *from, const char *to);
int kw_fs_mkdir(kw_fs_t *fs, const char *path);
int kw_fs_stat(kw_fs_t *fs, const char *path, kw_dirent_t *out);

int kw_fs_opendir(kw_fs_t *fs, kw_dir_t *dir, const char *path);
/* 1 = an entry was returned, 0 = end of directory, negative = error. */
int kw_fs_readdir(kw_dir_t *dir, kw_dirent_t *out);
int kw_fs_closedir(kw_dir_t *dir);

/* Blocks in use and in total (block size is dev->block_size). */
int kw_fs_usage(kw_fs_t *fs, uint32_t *used_blocks, uint32_t *total_blocks);

/* ---- convenience ------------------------------------------------------- */
/* Read / replace a whole small file. The write is atomic: after a power
 * cut the file holds either the old or the new content. */
int kw_fs_read_file(kw_fs_t *fs, const char *path, void *buf, uint32_t max);
int kw_fs_write_file(kw_fs_t *fs, const char *path, const void *buf, uint32_t size);

/* ---- modules stored as files (needs mod/kw_module.c) ------------------- */
/* insmod / run a .kwm file. */
int kw_fs_load_module(kw_fs_t *fs, const char *path, void *arg);
/* Load every *.kwm in a directory (e.g. at boot). Returns how many loaded. */
int kw_fs_load_modules(kw_fs_t *fs, const char *dir);

/* ---- shell commands (needs shell/kw_shell.c) --------------------------- */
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
