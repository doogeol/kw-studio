/* kw-rtos file system: littlefs glue, RAM disk and SPI NOR flash driver. */
#include <string.h>
#include "kw/kw_fs.h"

/* ---- littlefs <-> block device ----------------------------------------- */
static int bd_read(const struct lfs_config *c, lfs_block_t block, lfs_off_t off,
                   void *buf, lfs_size_t size)
{
    const kw_blockdev_t *d = ((kw_fs_t *)c->context)->dev;
    return d->read(d->ctx, block, off, buf, size) ? LFS_ERR_IO : 0;
}

static int bd_prog(const struct lfs_config *c, lfs_block_t block, lfs_off_t off,
                   const void *buf, lfs_size_t size)
{
    const kw_blockdev_t *d = ((kw_fs_t *)c->context)->dev;
    return d->prog(d->ctx, block, off, buf, size) ? LFS_ERR_IO : 0;
}

static int bd_erase(const struct lfs_config *c, lfs_block_t block)
{
    const kw_blockdev_t *d = ((kw_fs_t *)c->context)->dev;
    return d->erase(d->ctx, block) ? LFS_ERR_IO : 0;
}

static int bd_sync(const struct lfs_config *c)
{
    const kw_blockdev_t *d = ((kw_fs_t *)c->context)->dev;
    return (d->sync && d->sync(d->ctx)) ? LFS_ERR_IO : 0;
}

static int bd_lock(const struct lfs_config *c)
{
    return kw_mutex_lock(&((kw_fs_t *)c->context)->lock, KW_FOREVER) ? LFS_ERR_IO : 0;
}

static int bd_unlock(const struct lfs_config *c)
{
    return kw_mutex_unlock(&((kw_fs_t *)c->context)->lock) ? LFS_ERR_IO : 0;
}

/* littlefs result -> kw result. Non-negative values pass through. */
static int map(int r)
{
    if (r >= 0)
        return r;
    switch (r) {
    case LFS_ERR_NOENT:    return KW_ENOENT;
    case LFS_ERR_EXIST:    return KW_EEXIST;
    case LFS_ERR_NOSPC:    return KW_ENOSPC;
    case LFS_ERR_NOMEM:    return KW_ENOMEM;
    case LFS_ERR_NOTEMPTY: return KW_EBUSY;
    case LFS_ERR_NOTDIR:
    case LFS_ERR_ISDIR:
    case LFS_ERR_INVAL:
    case LFS_ERR_BADF:
    case LFS_ERR_NAMETOOLONG:
    case LFS_ERR_FBIG:     return KW_EINVAL;
    }
    return KW_EIO;
}

static int setup(kw_fs_t *fs, const kw_blockdev_t *dev)
{
    struct lfs_config *c = &fs->cfg;

    if (!fs || !dev || !dev->read || !dev->prog || !dev->erase ||
        !dev->read_size || !dev->prog_size || !dev->block_size ||
        dev->block_count < 4 ||
        KW_CFG_FS_CACHE % dev->read_size || KW_CFG_FS_CACHE % dev->prog_size ||
        dev->block_size % KW_CFG_FS_CACHE || (KW_CFG_FS_LOOKAHEAD & 7))
        return KW_EINVAL;
    memset(fs, 0, sizeof(*fs));
    kw_mutex_init(&fs->lock);
    fs->dev = dev;
    c->context = fs;
    c->read = bd_read;
    c->prog = bd_prog;
    c->erase = bd_erase;
    c->sync = bd_sync;
    c->lock = bd_lock;
    c->unlock = bd_unlock;
    c->read_size = dev->read_size;
    c->prog_size = dev->prog_size;
    c->block_size = dev->block_size;
    c->block_count = dev->block_count;
    c->block_cycles = KW_CFG_FS_BLOCK_CYCLES;
    c->cache_size = KW_CFG_FS_CACHE;
    c->lookahead_size = KW_CFG_FS_LOOKAHEAD;
    c->read_buffer = fs->read_buf;
    c->prog_buffer = fs->prog_buf;
    c->lookahead_buffer = fs->lookahead;
    return KW_OK;
}

int kw_fs_format(kw_fs_t *fs, const kw_blockdev_t *dev)
{
    int r = setup(fs, dev);
    return r ? r : map(lfs_format(&fs->lfs, &fs->cfg));
}

int kw_fs_mount(kw_fs_t *fs, const kw_blockdev_t *dev, int format_if_needed)
{
    int r = setup(fs, dev);
    if (r)
        return r;
    r = lfs_mount(&fs->lfs, &fs->cfg);
    if (r && format_if_needed) {
        r = lfs_format(&fs->lfs, &fs->cfg);
        if (!r)
            r = lfs_mount(&fs->lfs, &fs->cfg);
    }
    fs->mounted = (r == 0);
    return map(r);
}

int kw_fs_unmount(kw_fs_t *fs)
{
    if (!fs->mounted)
        return KW_EINVAL;
    fs->mounted = 0;
    return map(lfs_unmount(&fs->lfs));
}

/* ---- files ------------------------------------------------------------- */
int kw_fs_open(kw_fs_t *fs, kw_file_t *file, const char *path, int flags)
{
    if (!fs || !fs->mounted || !file || !path)
        return KW_EINVAL;
    memset(&file->cfg, 0, sizeof(file->cfg));
    file->cfg.buffer = file->buf;
    file->fs = fs;
    file->flags = flags;
    return map(lfs_file_opencfg(&fs->lfs, &file->f, path, flags, &file->cfg));
}

int kw_fs_close(kw_file_t *f) { return map(lfs_file_close(&f->fs->lfs, &f->f)); }
int kw_fs_sync(kw_file_t *f)  { return map(lfs_file_sync(&f->fs->lfs, &f->f)); }
int kw_fs_size(kw_file_t *f)  { return map((int)lfs_file_size(&f->fs->lfs, &f->f)); }

/* littlefs only asserts on access-mode misuse, and asserts are compiled
 * out here, so the mode is enforced in this layer. */
int kw_fs_read(kw_file_t *f, void *buf, uint32_t size)
{
    if (!(f->flags & LFS_O_RDONLY))
        return KW_EPERM;
    return map((int)lfs_file_read(&f->fs->lfs, &f->f, buf, size));
}

int kw_fs_write(kw_file_t *f, const void *buf, uint32_t size)
{
    if (!(f->flags & LFS_O_WRONLY))
        return KW_EPERM;
    return map((int)lfs_file_write(&f->fs->lfs, &f->f, buf, size));
}

int kw_fs_seek(kw_file_t *f, int32_t off, int whence)
{
    return map((int)lfs_file_seek(&f->fs->lfs, &f->f, off, whence));
}

/* ---- names ------------------------------------------------------------- */
#define CHECK_FS(fs) do { if (!(fs) || !(fs)->mounted) return KW_EINVAL; } while (0)

int kw_fs_remove(kw_fs_t *fs, const char *path)
{
    CHECK_FS(fs);
    return map(lfs_remove(&fs->lfs, path));
}

int kw_fs_rename(kw_fs_t *fs, const char *from, const char *to)
{
    CHECK_FS(fs);
    return map(lfs_rename(&fs->lfs, from, to));
}

int kw_fs_mkdir(kw_fs_t *fs, const char *path)
{
    CHECK_FS(fs);
    return map(lfs_mkdir(&fs->lfs, path));
}

static void to_dirent(const struct lfs_info *in, kw_dirent_t *out)
{
    strncpy(out->name, in->name, LFS_NAME_MAX);
    out->name[LFS_NAME_MAX] = 0;
    out->size = in->type == LFS_TYPE_REG ? in->size : 0;
    out->is_dir = in->type == LFS_TYPE_DIR;
}

int kw_fs_stat(kw_fs_t *fs, const char *path, kw_dirent_t *out)
{
    struct lfs_info info;
    int r;
    CHECK_FS(fs);
    r = lfs_stat(&fs->lfs, path, &info);
    if (!r && out)
        to_dirent(&info, out);
    return map(r);
}

int kw_fs_opendir(kw_fs_t *fs, kw_dir_t *dir, const char *path)
{
    CHECK_FS(fs);
    dir->fs = fs;
    return map(lfs_dir_open(&fs->lfs, &dir->d, path));
}

int kw_fs_readdir(kw_dir_t *dir, kw_dirent_t *out)
{
    struct lfs_info info;
    for (;;) {
        int r = lfs_dir_read(&dir->fs->lfs, &dir->d, &info);
        if (r <= 0)
            return map(r);
        if (strcmp(info.name, ".") == 0 || strcmp(info.name, "..") == 0)
            continue;
        to_dirent(&info, out);
        return 1;
    }
}

int kw_fs_closedir(kw_dir_t *dir) { return map(lfs_dir_close(&dir->fs->lfs, &dir->d)); }

int kw_fs_usage(kw_fs_t *fs, uint32_t *used_blocks, uint32_t *total_blocks)
{
    lfs_ssize_t used;
    CHECK_FS(fs);
    used = lfs_fs_size(&fs->lfs);
    if (used < 0)
        return map((int)used);
    if (used_blocks)
        *used_blocks = (uint32_t)used;
    if (total_blocks)
        *total_blocks = fs->dev->block_count;
    return KW_OK;
}

/* ---- whole-file helpers ------------------------------------------------ */
int kw_fs_read_file(kw_fs_t *fs, const char *path, void *buf, uint32_t max)
{
    kw_file_t f;
    int r = kw_fs_open(fs, &f, path, KW_O_RDONLY), c;
    if (r)
        return r;
    r = kw_fs_read(&f, buf, max);
    c = kw_fs_close(&f);
    return r < 0 ? r : (c ? c : r);
}

int kw_fs_write_file(kw_fs_t *fs, const char *path, const void *buf, uint32_t size)
{
    kw_file_t f;
    int r = kw_fs_open(fs, &f, path, KW_O_WRONLY | KW_O_CREAT | KW_O_TRUNC), c;
    if (r)
        return r;
    r = kw_fs_write(&f, buf, size);
    c = kw_fs_close(&f);            /* the new content becomes visible here */
    return r < 0 ? r : (c ? c : KW_OK);
}

/* ---- RAM disk ---------------------------------------------------------- */
static int ram_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    kw_ramdisk_t *rd = (kw_ramdisk_t *)ctx;
    memcpy(buf, rd->mem + block * rd->dev.block_size + off, size);
    return 0;
}

static int ram_prog(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size)
{
    kw_ramdisk_t *rd = (kw_ramdisk_t *)ctx;
    memcpy(rd->mem + block * rd->dev.block_size + off, buf, size);
    return 0;
}

static int ram_erase(void *ctx, uint32_t block)
{
    kw_ramdisk_t *rd = (kw_ramdisk_t *)ctx;
    memset(rd->mem + block * rd->dev.block_size, 0xFF, rd->dev.block_size);
    return 0;
}

void kw_ramdisk_init(kw_ramdisk_t *rd, void *mem, uint32_t block_size,
                     uint32_t block_count)
{
    rd->mem = (uint8_t *)mem;
    rd->dev.read = ram_read;
    rd->dev.prog = ram_prog;
    rd->dev.erase = ram_erase;
    rd->dev.sync = NULL;
    rd->dev.ctx = rd;
    rd->dev.read_size = 1;
    rd->dev.prog_size = 1;
    rd->dev.block_size = block_size;
    rd->dev.block_count = block_count;
}

/* ---- SPI NOR flash ----------------------------------------------------- */
#define NOR_WREN        0x06u   /* write enable */
#define NOR_RDSR        0x05u   /* read status register */
#define NOR_READ        0x03u
#define NOR_PP          0x02u   /* page program */
#define NOR_SE          0x20u   /* 4 KiB sector erase */
#define NOR_RDID        0x9Fu   /* JEDEC ID */
#define NOR_SR_BUSY     0x01u
#define NOR_SR_WEL      0x02u
#define NOR_PAGE        256u
#define NOR_SECTOR      4096u
#define NOR_BUSY_POLLS  4000000u

static void nor_cmd_addr(kw_spinor_t *n, uint8_t cmd, uint32_t addr)
{
    uint8_t hdr[4];
    hdr[0] = cmd;
    hdr[1] = (uint8_t)(addr >> 16);
    hdr[2] = (uint8_t)(addr >> 8);
    hdr[3] = (uint8_t)addr;
    n->xfer(n->ctx, hdr, NULL, 4);
}

static uint8_t nor_status(kw_spinor_t *n)
{
    uint8_t cmd = NOR_RDSR, sr = 0xFF;
    n->select(n->ctx, 1);
    n->xfer(n->ctx, &cmd, NULL, 1);
    n->xfer(n->ctx, NULL, &sr, 1);
    n->select(n->ctx, 0);
    return sr;
}

static int nor_wait_ready(kw_spinor_t *n)
{
    uint32_t polls;
    for (polls = 0; polls < NOR_BUSY_POLLS; polls++) {
        if (!(nor_status(n) & NOR_SR_BUSY))
            return 0;
        if (n->wait)
            n->wait(n->ctx);
        else
            kw_thread_yield();
    }
    return -1;                  /* stuck busy: no chip, or it failed */
}

/* Write-enable and confirm the chip latched it. */
static int nor_write_enable(kw_spinor_t *n)
{
    uint8_t cmd = NOR_WREN;
    n->select(n->ctx, 1);
    n->xfer(n->ctx, &cmd, NULL, 1);
    n->select(n->ctx, 0);
    return (nor_status(n) & NOR_SR_WEL) ? 0 : -1;
}

static int nor_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    kw_spinor_t *n = (kw_spinor_t *)ctx;
    n->select(n->ctx, 1);
    nor_cmd_addr(n, NOR_READ, block * NOR_SECTOR + off);
    n->xfer(n->ctx, NULL, (uint8_t *)buf, size);
    n->select(n->ctx, 0);
    return 0;
}

static int nor_prog(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size)
{
    kw_spinor_t *n = (kw_spinor_t *)ctx;
    const uint8_t *p = (const uint8_t *)buf;
    uint32_t addr = block * NOR_SECTOR + off;

    while (size) {
        /* A page program must not cross a 256-byte page boundary. */
        uint32_t chunk = NOR_PAGE - (addr & (NOR_PAGE - 1));
        if (chunk > size)
            chunk = size;
        if (nor_write_enable(n))
            return -1;
        n->select(n->ctx, 1);
        nor_cmd_addr(n, NOR_PP, addr);
        n->xfer(n->ctx, p, NULL, chunk);
        n->select(n->ctx, 0);
        if (nor_wait_ready(n))
            return -1;
        addr += chunk;
        p += chunk;
        size -= chunk;
    }
    return 0;
}

static int nor_erase(void *ctx, uint32_t block)
{
    kw_spinor_t *n = (kw_spinor_t *)ctx;
    if (nor_write_enable(n))
        return -1;
    n->select(n->ctx, 1);
    nor_cmd_addr(n, NOR_SE, block * NOR_SECTOR);
    n->select(n->ctx, 0);
    return nor_wait_ready(n);
}

int kw_spinor_init(kw_spinor_t *nor, uint32_t size_bytes)
{
    uint8_t cmd = NOR_RDID;

    if (!nor || !nor->select || !nor->xfer)
        return KW_EINVAL;
    nor->select(nor->ctx, 1);
    nor->xfer(nor->ctx, &cmd, NULL, 1);
    nor->xfer(nor->ctx, NULL, nor->id, 3);
    nor->select(nor->ctx, 0);
    /* All zeros or all ones: nothing is driving the bus. */
    if ((nor->id[0] == 0x00 && nor->id[1] == 0x00) ||
        (nor->id[0] == 0xFF && nor->id[1] == 0xFF))
        return KW_EIO;
    if (!size_bytes) {
        /* Most parts encode log2(bytes) in the third ID byte. */
        if (nor->id[2] < 0x10 || nor->id[2] > 0x18)
            return KW_EINVAL;   /* unknown size, or beyond 3-byte addressing */
        size_bytes = 1u << nor->id[2];
    }
    if (size_bytes > 0x1000000u || size_bytes < 4 * NOR_SECTOR)
        return KW_EINVAL;
    if (nor_wait_ready(nor))
        return KW_EIO;
    nor->size = size_bytes;
    nor->dev.read = nor_read;
    nor->dev.prog = nor_prog;
    nor->dev.erase = nor_erase;
    nor->dev.sync = NULL;
    nor->dev.ctx = nor;
    nor->dev.read_size = 1;
    nor->dev.prog_size = 1;
    nor->dev.block_size = NOR_SECTOR;
    nor->dev.block_count = size_bytes / NOR_SECTOR;
    return KW_OK;
}
