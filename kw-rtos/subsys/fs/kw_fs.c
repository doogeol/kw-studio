/* kw-rtos file system: littlefs glue and SPI NOR flash driver.
 *
 * Locks: every call takes the mutex of its file system once, here and not inside littlefs. Under it stand littlefs'
 * state, `mounted`, the lists of open objects and their flag `open`. mounts_lock protects the list of mounted file
 * systems; who needs both takes mounts_lock first. */
#include <string.h>
#include <kw/kw_fs.h>
#include <kw/kw_export.h>

/* Not exported: mounting, formatting and kw_fs_set_root(). A module works on kw_fs_root(). */
KW_EXPORT_HEADER(fs, "kw/kw_fs.h");
KW_EXPORT_RULE(fs, "opaque kw_fs");                 /* modules hand the pointer on */
KW_EXPORT_RULE(fs, "nofollow lfs_file_config lfs_attr");       /* pointers of littlefs inside an open file */
KW_EXPORT_RULE(fs, "const KW_FS_O_RDONLY KW_FS_O_WRONLY KW_FS_O_RDWR KW_FS_O_CREAT KW_FS_O_EXCL KW_FS_O_TRUNC KW_FS_O_APPEND");
KW_EXPORT_RULE(fs, "const KW_FS_SEEK_SET KW_FS_SEEK_CUR KW_FS_SEEK_END");

static kw_fs_t *mounts;                     /* linked by kw_fs_t.next */
/* Initialised here, because kw_fs_mount() may be the first call of all: an empty wait queue points to itself. */
static kw_mutex_t mounts_lock = { .waitq = { &mounts_lock.waitq, &mounts_lock.waitq } };
static kw_fs_t *volatile root;              /* one aligned word */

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

/* ---- locks ------------------------------------------------------------- */
/* KW_OK: `fs` is mounted and its mutex is held. The first test keeps the call away from the mutex of an object that was
 * never mounted, the second one sees an unmount that this call has waited for. */
static int lock_fs(kw_fs_t *fs)
{
    int r;

    if (!fs || !fs->mounted)
        return KW_EINVAL;
    r = kw_mutex_lock(&fs->lock, KW_FOREVER);
    if (r == KW_OK && !fs->mounted) {
        (void)kw_mutex_unlock(&fs->lock);
        r = KW_EINVAL;
    }
    return r;
}

/* The end of a call that holds the mutex: gives it back and translates littlefs' result. */
static int leave(kw_fs_t *fs, int r)
{
    (void)kw_mutex_unlock(&fs->lock);
    return map(r);
}

/* lock_fs() for a call on an open object, whose flag is `open`. */
static int lock_open(kw_fs_t *fs, const uint8_t *open)
{
    int r = lock_fs(fs);

    if (r == KW_OK && !*open)
        r = leave(fs, LFS_ERR_BADF);
    return r;
}

/* ---- mount ------------------------------------------------------------- */
/* Takes `fs` out of the list of mounted file systems, if it is in it. What is open on it ends here, and nothing is
 * written. mounts_lock is held. */
static void forget(kw_fs_t *fs)
{
    kw_fs_t **link = &mounts;
    kw_file_t *f;
    kw_dir_t *d;

    while (*link && *link != fs)
        link = &(*link)->next;
    if (!*link)
        return;
    *link = fs->next;
    fs->mounted = 0;
    for (f = fs->files; f; f = f->next)
        f->open = 0;
    for (d = fs->dirs; d; d = d->next)
        d->open = 0;
}

/* Checks `dev` and fills in `fs`, which may be mounted still: a second mount without an unmount. mounts_lock is held. */
static int setup(kw_fs_t *fs, const kw_blockdev_t *dev)
{
    struct lfs_config *c = &fs->cfg;

    if (!fs || !dev || !dev->read || !dev->prog || !dev->erase ||
        !dev->read_size || !dev->prog_size || !dev->block_size ||
        dev->block_count < 4 ||
        KW_CFG_FS_CACHE % dev->read_size || KW_CFG_FS_CACHE % dev->prog_size ||
        dev->block_size % KW_CFG_FS_CACHE || (KW_CFG_FS_LOOKAHEAD & 7))
        return KW_EINVAL;
    forget(fs);
    memset(fs, 0, sizeof(*fs));
    kw_mutex_init(&fs->lock);
    fs->dev = dev;
    c->context = fs;
    c->read = bd_read;
    c->prog = bd_prog;
    c->erase = bd_erase;
    c->sync = bd_sync;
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
    int r = kw_mutex_lock(&mounts_lock, KW_FOREVER);

    if (r)
        return r;
    r = setup(fs, dev);
    if (!r)
        r = map(lfs_format(&fs->lfs, &fs->cfg));
    (void)kw_mutex_unlock(&mounts_lock);
    return r;
}

int kw_fs_mount(kw_fs_t *fs, const kw_blockdev_t *dev, int format_if_needed)
{
    int r = kw_mutex_lock(&mounts_lock, KW_FOREVER);

    if (r)
        return r;
    r = setup(fs, dev);
    if (!r) {
        r = lfs_mount(&fs->lfs, &fs->cfg);
        if (r && format_if_needed) {
            r = lfs_format(&fs->lfs, &fs->cfg);
            if (!r)
                r = lfs_mount(&fs->lfs, &fs->cfg);
        }
        if (!r) {
            fs->next = mounts;
            mounts = fs;
            fs->mounted = 1;
        }
        r = map(r);
    }
    (void)kw_mutex_unlock(&mounts_lock);
    return r;
}

int kw_fs_unmount(kw_fs_t *fs)
{
    int r = kw_mutex_lock(&mounts_lock, KW_FOREVER);

    if (r)
        return r;
    r = lock_fs(fs);
    if (r == KW_OK) {
        forget(fs);
        r = leave(fs, lfs_unmount(&fs->lfs));
    }
    (void)kw_mutex_unlock(&mounts_lock);
    return r;
}

void kw_fs_set_root(kw_fs_t *fs) { root = fs; }
kw_fs_t *kw_fs_root(void) { return root; }
KW_EXPORT(fs, kw_fs_root);

/* ---- files ------------------------------------------------------------- */
int kw_fs_open(kw_fs_t *fs, kw_file_t *file, const char *path, int flags)
{
    kw_file_t *f;
    int r;

    if (!file || !path || !(flags & KW_FS_O_RDWR))
        return KW_EINVAL;
    file->fs = fs;                  /* before the mutex, and never cleared: a call on the object finds the right mutex */
    r = lock_fs(fs);
    if (r)
        return r;
    for (f = fs->files; f; f = f->next)
        if (f == file) {            /* a second link would close the lists of this file and of littlefs to a circle */
            (void)kw_mutex_unlock(&fs->lock);
            return KW_EBUSY;
        }
    memset(&file->cfg, 0, sizeof(file->cfg));
    file->cfg.buffer = file->buf;
    r = lfs_file_opencfg(&fs->lfs, &file->f, path, flags, &file->cfg);
    file->open = r == 0;
    if (!r) {
        file->next = fs->files;
        fs->files = file;
    }
    return leave(fs, r);
}
KW_EXPORT(fs, kw_fs_open);

/* The mutex is held and the file is open. littlefs lets go of the file also when its last write fails. */
static int close_file(kw_fs_t *fs, kw_file_t *file)
{
    kw_file_t **link = &fs->files;

    while (*link && *link != file)
        link = &(*link)->next;
    if (*link)
        *link = file->next;
    file->open = 0;
    return lfs_file_close(&fs->lfs, &file->f);
}

static int close_dir(kw_fs_t *fs, kw_dir_t *dir)
{
    kw_dir_t **link = &fs->dirs;

    while (*link && *link != dir)
        link = &(*link)->next;
    if (*link)
        *link = dir->next;
    dir->open = 0;
    return lfs_dir_close(&fs->lfs, &dir->d);
}

int kw_fs_close(kw_file_t *f)
{
    kw_fs_t *fs = f->fs;
    int r = lock_open(fs, &f->open);

    return r ? r : leave(fs, close_file(fs, f));
}
KW_EXPORT(fs, kw_fs_close);

int kw_fs_sync(kw_file_t *f)
{
    kw_fs_t *fs = f->fs;
    int r = lock_open(fs, &f->open);

    return r ? r : leave(fs, lfs_file_sync(&fs->lfs, &f->f));
}
KW_EXPORT(fs, kw_fs_sync);

int kw_fs_size(kw_file_t *f)
{
    kw_fs_t *fs = f->fs;
    int r = lock_open(fs, &f->open);

    return r ? r : leave(fs, (int)lfs_file_size(&fs->lfs, &f->f));
}
KW_EXPORT(fs, kw_fs_size);

/* littlefs only asserts on access-mode misuse, and asserts are compiled
 * out here, so the mode is enforced in this layer. */
int kw_fs_read(kw_file_t *f, void *buf, uint32_t size)
{
    kw_fs_t *fs = f->fs;
    int r = lock_open(fs, &f->open);

    if (r)
        return r;
    if (!(f->f.flags & LFS_O_RDONLY)) {
        (void)kw_mutex_unlock(&fs->lock);
        return KW_EPERM;
    }
    return leave(fs, (int)lfs_file_read(&fs->lfs, &f->f, buf, size));
}
KW_EXPORT(fs, kw_fs_read);

int kw_fs_write(kw_file_t *f, const void *buf, uint32_t size)
{
    kw_fs_t *fs = f->fs;
    int r = lock_open(fs, &f->open);

    if (r)
        return r;
    if (!(f->f.flags & LFS_O_WRONLY)) {
        (void)kw_mutex_unlock(&fs->lock);
        return KW_EPERM;
    }
    return leave(fs, (int)lfs_file_write(&fs->lfs, &f->f, buf, size));
}
KW_EXPORT(fs, kw_fs_write);

int kw_fs_seek(kw_file_t *f, int32_t off, int whence)
{
    kw_fs_t *fs = f->fs;
    int r = lock_open(fs, &f->open);

    return r ? r : leave(fs, (int)lfs_file_seek(&fs->lfs, &f->f, off, whence));
}
KW_EXPORT(fs, kw_fs_seek);

/* ---- names ------------------------------------------------------------- */
int kw_fs_remove(kw_fs_t *fs, const char *path)
{
    int r = lock_fs(fs);

    return r ? r : leave(fs, lfs_remove(&fs->lfs, path));
}
KW_EXPORT(fs, kw_fs_remove);

int kw_fs_rename(kw_fs_t *fs, const char *from, const char *to)
{
    int r = lock_fs(fs);

    return r ? r : leave(fs, lfs_rename(&fs->lfs, from, to));
}
KW_EXPORT(fs, kw_fs_rename);

int kw_fs_mkdir(kw_fs_t *fs, const char *path)
{
    int r = lock_fs(fs);

    return r ? r : leave(fs, lfs_mkdir(&fs->lfs, path));
}
KW_EXPORT(fs, kw_fs_mkdir);

static void to_dirent(const struct lfs_info *in, kw_fs_dirent_t *out)
{
    strncpy(out->name, in->name, LFS_NAME_MAX);
    out->name[LFS_NAME_MAX] = 0;
    out->size = in->type == LFS_TYPE_REG ? in->size : 0;
    out->is_dir = in->type == LFS_TYPE_DIR;
}

int kw_fs_stat(kw_fs_t *fs, const char *path, kw_fs_dirent_t *out)
{
    struct lfs_info info;
    int r = lock_fs(fs);

    if (r)
        return r;
    r = leave(fs, lfs_stat(&fs->lfs, path, &info));
    if (!r && out)
        to_dirent(&info, out);
    return r;
}
KW_EXPORT(fs, kw_fs_stat);

int kw_fs_opendir(kw_fs_t *fs, kw_dir_t *dir, const char *path)
{
    kw_dir_t *d;
    int r;

    dir->fs = fs;                   /* as in kw_fs_open() */
    r = lock_fs(fs);
    if (r)
        return r;
    for (d = fs->dirs; d; d = d->next)
        if (d == dir) {
            (void)kw_mutex_unlock(&fs->lock);
            return KW_EBUSY;
        }
    r = lfs_dir_open(&fs->lfs, &dir->d, path);
    dir->open = r == 0;
    if (!r) {
        dir->next = fs->dirs;
        fs->dirs = dir;
    }
    return leave(fs, r);
}
KW_EXPORT(fs, kw_fs_opendir);

int kw_fs_readdir(kw_dir_t *dir, kw_fs_dirent_t *out)
{
    kw_fs_t *fs = dir->fs;
    struct lfs_info info;
    int r = lock_open(fs, &dir->open);

    if (r)
        return r;
    do
        r = lfs_dir_read(&fs->lfs, &dir->d, &info);
    while (r > 0 && (strcmp(info.name, ".") == 0 || strcmp(info.name, "..") == 0));
    r = leave(fs, r);
    if (r > 0)
        to_dirent(&info, out);
    return r;
}
KW_EXPORT(fs, kw_fs_readdir);

int kw_fs_closedir(kw_dir_t *dir)
{
    kw_fs_t *fs = dir->fs;
    int r = lock_open(fs, &dir->open);

    return r ? r : leave(fs, close_dir(fs, dir));
}
KW_EXPORT(fs, kw_fs_closedir);

int kw_fs_usage(kw_fs_t *fs, uint32_t *used_blocks, uint32_t *total_blocks)
{
    uint32_t total;
    int r = lock_fs(fs);

    if (r)
        return r;
    total = fs->cfg.block_count;
    r = leave(fs, (int)lfs_fs_size(&fs->lfs));
    if (r < 0)
        return r;
    if (used_blocks)
        *used_blocks = (uint32_t)r;
    if (total_blocks)
        *total_blocks = total;
    return KW_OK;
}
KW_EXPORT(fs, kw_fs_usage);

/* ---- the end of a module ----------------------------------------------- */
uint32_t kw_fs_purge(uintptr_t lo, uintptr_t hi)
{
    kw_fs_t *fs;
    uint32_t count = 0;

    if (kw_mutex_lock(&mounts_lock, KW_FOREVER) != KW_OK)
        return 0;
    for (fs = mounts; fs; fs = fs->next) {
        kw_file_t *f, *next_file;
        kw_dir_t *d, *next_dir;

        if (lock_fs(fs) != KW_OK)
            continue;
        for (f = fs->files; f; f = next_file) {
            next_file = f->next;
            if ((uintptr_t)f >= lo && (uintptr_t)f < hi) {
                (void)close_file(fs, f);    /* an error of the device: the file is closed all the same */
                count++;
            }
        }
        for (d = fs->dirs; d; d = next_dir) {
            next_dir = d->next;
            if ((uintptr_t)d >= lo && (uintptr_t)d < hi) {
                (void)close_dir(fs, d);
                count++;
            }
        }
        (void)kw_mutex_unlock(&fs->lock);
    }
    (void)kw_mutex_unlock(&mounts_lock);
    return count;
}

/* ---- whole-file helpers ------------------------------------------------ */
int kw_fs_read_file(kw_fs_t *fs, const char *path, void *buf, uint32_t max)
{
    kw_file_t f;
    int r = kw_fs_open(fs, &f, path, KW_FS_O_RDONLY), c;
    if (r)
        return r;
    r = kw_fs_read(&f, buf, max);
    c = kw_fs_close(&f);
    return r < 0 ? r : (c ? c : r);
}
KW_EXPORT(fs, kw_fs_read_file);

int kw_fs_write_file(kw_fs_t *fs, const char *path, const void *buf, uint32_t size)
{
    kw_file_t f;
    int r = kw_fs_open(fs, &f, path, KW_FS_O_WRONLY | KW_FS_O_CREAT | KW_FS_O_TRUNC), c;
    if (r)
        return r;
    r = kw_fs_write(&f, buf, size);
    c = kw_fs_close(&f);            /* the new content becomes visible here */
    return r < 0 ? r : (c ? c : KW_OK);
}
KW_EXPORT(fs, kw_fs_write_file);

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
