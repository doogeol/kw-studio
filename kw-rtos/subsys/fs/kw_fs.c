/* kw-rtos file system: the wrapper of littlefs.
 *
 * Locks: every call takes the mutex of its file system once, here and not inside littlefs. Under it stand littlefs'
 * state, `mounted`, the lists of open objects and their flag `open`. mounts_lock protects the list of mounted file
 * systems; who needs both takes mounts_lock first.
 * kw-rtos 파일 시스템의 littlefs 래퍼다. 호출할 때마다 littlefs 내부가 아니라 여기서 해당 파일 시스템의 mutex를 한 번 잡는다.
 * 이 mutex가 littlefs 상태, `mounted`, 열린 객체 목록과 각 객체의 `open` 플래그를 보호한다. mounts_lock은 마운트된 파일 시스템
 * 목록을 보호한다. 둘 다 필요하면 mounts_lock을 먼저 잡는다. */
#include <string.h>
#include <kw/guard.h>
#include <kw/kw_fs.h>
#include <kw/kw_export.h>

/* Not exported: mounting, formatting, kw_fs_set_root() and kw_fs_bad_requests(). A module works on kw_fs_root().
 * 마운트, 포맷, kw_fs_set_root()와 kw_fs_bad_requests()는 내보내지 않는다. 모듈은 kw_fs_root()에서 작업한다. */
KW_EXPORT_HEADER(fs, "kw/kw_fs.h");
KW_EXPORT_RULE(fs, "opaque kw_fs");                 /* modules hand the pointer on / 모듈은 포인터를 전달한다 */
KW_EXPORT_RULE(fs, "nofollow lfs_file_config lfs_attr");       /* pointers of littlefs inside an open file
                                                                * 열린 파일 안의 littlefs 포인터 */
KW_EXPORT_RULE(fs, "const " KW_EXPORT_CODES
               " KW_FS_O_RDONLY KW_FS_O_WRONLY KW_FS_O_RDWR KW_FS_O_CREAT KW_FS_O_EXCL KW_FS_O_TRUNC KW_FS_O_APPEND");
KW_EXPORT_RULE(fs, "const KW_FS_SEEK_SET KW_FS_SEEK_CUR KW_FS_SEEK_END");

static kw_fs_t *mounts;                     /* linked by kw_fs_t.next / kw_fs_t.next로 연결한다 */
/* Initialised here, because kw_fs_mount() may be the first call of all: an empty wait queue points to itself.
 * kw_fs_mount()가 첫 호출일 수 있어 여기서 초기화한다. 빈 대기 큐는 자신을 가리킨다. */
static kw_mutex_t mounts_lock = { .waitq = { &mounts_lock.waitq, &mounts_lock.waitq } };
static kw_fs_t *volatile root;              /* one aligned word / 정렬된 한 워드 */

/* ---- littlefs <-> block device -----------------------------------------
 * littlefs와 블록 장치 사이의 연결 */
/* 1: the piece lies in a block of the device and is made of whole units. littlefs asks for something else only when its own
 * state or what it has read from the medium is damaged; that must not reach a driver. Checked against the configuration that
 * littlefs works with; the driver has a geometry of its own.
 * 조각이 장치의 한 블록 안에 있고 온전한 단위로 구성되면 1이다. littlefs가 다른 형태를 요청하는 경우는 자체 상태나 매체에서
 * 읽은 내용이 손상됐을 때뿐이므로 드라이버까지 보내면 안 된다. littlefs가 사용하는 설정과 대조한다. 드라이버에는 자체 장치
 * 구조 정보가 있다. */
static __attribute__((noinline)) int bd_ok(const struct lfs_config *c, lfs_block_t block, lfs_off_t off, lfs_size_t size,
                                           lfs_size_t unit)
{
    kw_fs_t *fs = c->context;

    if (KW_GUARD_CHECK(FS_L3, block < c->block_count && kw_span_ok(off, size, c->block_size) && off % unit == 0u &&
                              size % unit == 0u))
        return 1;
    fs->bad_requests++;
    return 0;
}

static int bd_read(const struct lfs_config *c, lfs_block_t block, lfs_off_t off,
                   void *buf, lfs_size_t size)
{
    const kw_blockdev_t *d = ((kw_fs_t *)c->context)->dev;
    if (!bd_ok(c, block, off, size, c->read_size))
        return LFS_ERR_INVAL;
    return d->read(d->ctx, block, off, buf, size) ? LFS_ERR_IO : 0;
}

static int bd_prog(const struct lfs_config *c, lfs_block_t block, lfs_off_t off,
                   const void *buf, lfs_size_t size)
{
    const kw_blockdev_t *d = ((kw_fs_t *)c->context)->dev;
    if (!bd_ok(c, block, off, size, c->prog_size))
        return LFS_ERR_INVAL;
    return d->prog(d->ctx, block, off, buf, size) ? LFS_ERR_IO : 0;
}

static int bd_erase(const struct lfs_config *c, lfs_block_t block)
{
    const kw_blockdev_t *d = ((kw_fs_t *)c->context)->dev;
    if (!bd_ok(c, block, 0u, c->block_size, 1u))
        return LFS_ERR_INVAL;
    return d->erase(d->ctx, block) ? LFS_ERR_IO : 0;
}

static int bd_sync(const struct lfs_config *c)
{
    const kw_blockdev_t *d = ((kw_fs_t *)c->context)->dev;
    return (d->sync && d->sync(d->ctx)) ? LFS_ERR_IO : 0;
}

/* littlefs result -> kw result. Non-negative values pass through.
 * littlefs 결과를 kw 결과로 변환한다. 음수가 아니면 그대로 넘긴다. */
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

/* ---- locks -------------------------------------------------------------
 * 잠금 */
/* KW_OK: `fs` is mounted and its mutex is held. The first test keeps the call away from the mutex of an object that was
 * never mounted, the second one sees an unmount that this call has waited for.
 * KW_OK이면 `fs`가 마운트돼 있고 해당 mutex를 잡은 상태다. 첫 검사는 한 번도 마운트하지 않은 객체의 mutex에 접근하지 않도록
 * 하고 두 번째 검사는 이 호출이 기다린 사이의 마운트 해제를 감지한다. */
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

/* The end of a call that holds the mutex: gives it back and translates littlefs' result.
 * mutex를 잡은 호출을 마치며 잠금을 돌려주고 littlefs 결과를 변환한다. */
static int leave(kw_fs_t *fs, int r)
{
    (void)kw_mutex_unlock(&fs->lock);
    return map(r);
}

/* lock_fs() for a call on an open object, whose flag is `open`.
 * 열린 객체를 다루는 호출용 lock_fs()다. 해당 객체의 플래그는 `open`이다. */
static int lock_open(kw_fs_t *fs, const uint8_t *open)
{
    int r = lock_fs(fs);

    if (r == KW_OK && !*open)
        r = leave(fs, LFS_ERR_BADF);
    return r;
}

/* ---- mount -------------------------------------------------------------
 * 마운트 */
/* Takes `fs` out of the list of mounted file systems, if it is in it. What is open on it ends here, and nothing is
 * written. mounts_lock is held.
 * `fs`가 마운트된 파일 시스템 목록에 있으면 제거한다. 열린 객체는 여기서 닫고 아무것도 쓰지 않는다. mounts_lock을 잡은 상태다. */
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

/* Checks `dev` and fills in `fs`, which may be mounted still: a second mount without an unmount. mounts_lock is held.
 * `dev`를 검사하고 `fs`를 채운다. 마운트 해제 없이 다시 마운트하면 `fs`는 여전히 마운트돼 있을 수 있다. mounts_lock을 잡은
 * 상태다. */
static int setup(kw_fs_t *fs, const kw_blockdev_t *dev)
{
    struct lfs_config *c = &fs->cfg;
    uint32_t units;

    if (!fs || !dev || !dev->read || !dev->prog || !dev->erase ||
        !dev->read_size || !dev->prog_size || !dev->block_size ||
        dev->block_count < 4 ||
        KW_CFG_FS_CACHE % dev->read_size || KW_CFG_FS_CACHE % dev->prog_size ||
        dev->block_size % KW_CFG_FS_CACHE || (KW_CFG_FS_LOOKAHEAD & 7) ||
        !kw_span_mul(dev->block_size / dev->read_size, dev->block_count, &units))   /* a driver counts in these, with 32 bits
             * 드라이버는 이 단위로 32비트에서 센다 */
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

/* Mounts what is on the medium. A file system that was made for another size of device is damage, not a wrong argument: littlefs
 * refuses it, and so does the comparison behind it, by the number that littlefs then works with.
 * 매체의 파일 시스템을 마운트한다. 크기가 다른 장치용으로 만든 파일 시스템은 인자 오류가 아니라 손상으로 판단한다. littlefs가
 * 거부하며 뒤이어 littlefs가 실제 사용하는 수치를 비교할 때도 거부한다. */
static __attribute__((noinline)) int mount_medium(kw_fs_t *fs)
{
    int r = lfs_mount(&fs->lfs, &fs->cfg);

    if (r == LFS_ERR_INVAL)
        return LFS_ERR_CORRUPT;
    if (r == 0 && !KW_GUARD_CHECK(FS_L1, fs->lfs.block_count == fs->dev->block_count)) {
        (void)lfs_unmount(&fs->lfs);
        r = LFS_ERR_CORRUPT;
    }
    return r;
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
        r = mount_medium(fs);
        if (r && format_if_needed) {
            r = lfs_format(&fs->lfs, &fs->cfg);
            if (!r)
                r = mount_medium(fs);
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

/* ---- files -------------------------------------------------------------
 * 파일 */
int kw_fs_open(kw_fs_t *fs, kw_file_t *file, const char *path, int flags)
{
    kw_file_t *f;
    int r;

    if (!file || !path || !(flags & KW_FS_O_RDWR))
        return KW_EINVAL;
    file->fs = fs;                  /* before the mutex, and never cleared: a call on the object finds the right mutex
                                     * mutex를 잡기 전에 설정하고 절대 지우지 않아 객체에 대한 호출이 올바른 mutex를 찾는다 */
    r = lock_fs(fs);
    if (r)
        return r;
    for (f = fs->files; f; f = f->next)
        if (f == file) {            /* a second link would close the lists of this file and of littlefs to a circle
                                     * 두 번 연결하면 이 파일과 littlefs의 목록 모두 원형이 된다 */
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

/* The mutex is held and the file is open. littlefs lets go of the file also when its last write fails.
 * mutex를 잡고 파일을 연 상태다. littlefs는 마지막 쓰기가 실패해도 파일을 놓아준다. */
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
 * out here, so the mode is enforced in this layer.
 * littlefs는 접근 모드를 잘못 쓰면 단언문만 검사한다. 여기서는 단언문을 빌드에서 빼므로 이 계층에서 모드를 확인한다. */
int kw_fs_read(kw_file_t *f, void *buf, uint32_t size)
{
    kw_fs_t *fs = f->fs;
    /* Here, because a small piece comes from the cache of littlefs: no driver would see where it goes.
     * 작은 조각은 littlefs 캐시에서 나와 드라이버가 목적지를 확인할 수 없으므로 여기서 검사한다. */
    int r = size == 0u || KW_GUARD_CHECK(MEM_M1, kw_guard_dest(buf, size)) ? lock_open(fs, &f->open) : KW_EINVAL;

    if (r)
        return r;
    if (!(f->f.flags & LFS_O_RDONLY)) {
        (void)kw_mutex_unlock(&fs->lock);
        return KW_EPERM;
    }
    return leave(fs, (int)lfs_file_read(&fs->lfs, &f->f, buf, size));
}
KW_EXPORT(fs, kw_fs_read);

/* More bytes than a file can have. littlefs adds them to the position, which could go round in 32 bits.
 * 파일이 가질 수 있는 최대 바이트 수를 넘는다. littlefs가 이를 현재 위치에 더하면 32비트에서 오버플로가 날 수 있다. */
static int too_long(uint32_t size) { return size > (uint32_t)LFS_FILE_MAX; }

int kw_fs_write(kw_file_t *f, const void *buf, uint32_t size)
{
    kw_fs_t *fs = f->fs;
    int r = too_long(size) ? KW_EINVAL : lock_open(fs, &f->open);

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

/* ---- names -------------------------------------------------------------
 * 이름 */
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

    dir->fs = fs;                   /* as in kw_fs_open() / kw_fs_open()과 같다 */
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

uint32_t kw_fs_bad_requests(kw_fs_t *fs)
{
    uint32_t n = 0;

    if (lock_fs(fs) == KW_OK) {
        n = fs->bad_requests;
        (void)kw_mutex_unlock(&fs->lock);
    }
    return n;
}

/* ---- the end of a module -----------------------------------------------
 * 모듈 종료 */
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
                (void)close_file(fs, f);    /* an error of the device: the file is closed all the same
                                             * 장치에 오류가 나도 파일은 닫힌다 */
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

/* ---- whole-file helpers ------------------------------------------------
 * 파일 전체를 다루는 보조 함수 */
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
    int r = too_long(size) ? KW_EINVAL :        /* before the old content is given up / 기존 내용을 버리기 전에 처리한다 */
                             kw_fs_open(fs, &f, path, KW_FS_O_WRONLY | KW_FS_O_CREAT | KW_FS_O_TRUNC), c;
    if (r)
        return r;
    r = kw_fs_write(&f, buf, size);
    c = kw_fs_close(&f);            /* the new content becomes visible here / 여기서 새 내용이 보이기 시작한다 */
    return r < 0 ? r : (c ? c : KW_OK);
}
KW_EXPORT(fs, kw_fs_write_file);
