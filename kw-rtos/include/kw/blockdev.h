/* kw-rtos block device: storage as the file system wants it, and the RAM disk. Needs no kernel and no littlefs. */
#ifndef KW_BLOCKDEV_H
#define KW_BLOCKDEV_H

#include <stdint.h>
#include <kw/kw_err.h>
#include <kw/span.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Storage driver, supplied by the caller of kw_fs_mount(), which calls the functions in thread context, one at a time
 * per file system. They return 0 on success. Offsets and sizes passed in are multiples of read_size / prog_size. A
 * block must be erased before it is programmed; erased bytes read as 0xFF. Anybody may call the functions, so a driver
 * refuses a block from block_count on and a piece that leaves its block, before it computes an address: KW_EINVAL. */
typedef struct kw_blockdev {
    int (*read)(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size);
    int (*prog)(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size);
    int (*erase)(void *ctx, uint32_t block);
    int (*sync)(void *ctx);         /* what was programmed is on the medium; may be NULL */
    void *ctx;                      /* first argument of the functions */
    uint32_t read_size, prog_size;  /* smallest read and program, bytes */
    uint32_t block_size;            /* what one erase clears, bytes */
    uint32_t block_count;
} kw_blockdev_t;

/* Storage in RAM: tests, scratch files. */
typedef struct kw_ramdisk {
    uint8_t *mem;
    kw_blockdev_t dev;              /* pass &dev to kw_fs_mount() */
    struct kw_seal top;             /* private: bytes of the disk, for the last check before memory is touched */
} kw_ramdisk_t;

/* Fills in `rd`, which must stay valid while its device is in use. The contents of `mem` are kept: unless they hold a file
 * system, format it.
 *   mem_bytes                 how large `mem` really is: sizeof
 *   block_size, block_count   the disk; a rest of `mem` behind it stays unused
 * KW_OK; KW_EINVAL, and `rd` is not touched: mem is NULL, a size is 0, block_size * block_count does not fit in mem_bytes or
 * in 32 bits. Any context.
 *
 * The functions of rd->dev return 0; KW_EINVAL: a block or a piece outside the disk, buf NULL, a read into the
 * running firmware; KW_EGUARD: see kw/guard.h. */
int kw_ramdisk_init(kw_ramdisk_t *rd, void *mem, uint32_t mem_bytes, uint32_t block_size, uint32_t block_count);

#ifdef __cplusplus
}
#endif
#endif /* KW_BLOCKDEV_H */
