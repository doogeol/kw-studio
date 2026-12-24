/* kw-rtos file system tests (host): littlefs through kw_fs on a RAM disk
 * and on a simulated SPI NOR flash chip, including power cuts. */
#include "kw_test.h"
#include "kw/kw_fs.h"

/* ---- simulated SPI NOR flash chip -------------------------------------- */
/* Behaves like a real part where it matters to a driver and a file system:
 * programming can only clear bits, needs a write-enable first and wraps
 * inside a 256-byte page; erase works on whole 4 KiB sectors. It can also
 * lose power in the middle of a program or erase. */
#define NOR_SIZE (256u * 1024u)

struct norsim {
    uint8_t mem[NOR_SIZE];
    uint8_t cmd, wel, selected, present;
    uint8_t hdr[4];
    uint32_t n, addr;
    long ops_left;              /* program/erase operations until power fails */
    int dead;                   /* power is gone: the chip ignores everything */
    uint32_t violations, programs, erases, max_page_run;
};

static struct norsim nor;

static void nor_select(void *ctx, int on)
{
    struct norsim *s = (struct norsim *)ctx;
    if (on) {
        s->n = 0;
        s->cmd = 0;
    } else if (s->selected && !s->dead) {
        if (s->cmd == 0x06) {
            s->wel = 1;
        } else if (s->cmd == 0x20 && s->n == 4) {      /* sector erase */
            uint32_t base = s->addr & ~4095u & (NOR_SIZE - 1), len = 4096;
            if (!s->wel)
                s->violations++;
            else {
                if (s->ops_left == 0) {                 /* power fails mid-erase */
                    len = 1500;
                    s->dead = 1;
                } else if (s->ops_left > 0) {
                    s->ops_left--;
                }
                memset(s->mem + base, 0xFF, len);
                s->erases++;
            }
            s->wel = 0;
        } else if (s->cmd == 0x02) {
            s->wel = 0;
        }
    }
    s->selected = (uint8_t)on;
}

static void nor_byte(struct norsim *s, uint8_t out, uint8_t *in)
{
    *in = 0xFF;
    if (s->dead || !s->present)
        return;
    if (s->n == 0) {
        s->cmd = out;
        if (out == 0x02 && s->wel) {
            if (s->ops_left == 0)
                s->dead = 1;                            /* fails before the data */
            else if (s->ops_left > 0)
                s->ops_left--;
            s->programs++;
        }
        s->n = 1;
        return;
    }
    switch (s->cmd) {
    case 0x9F: {
        static const uint8_t id[3] = { 0xEF, 0x40, 0x12 };  /* 2^18 = 256 KiB */
        if (s->n <= 3)
            *in = id[s->n - 1];
        break;
    }
    case 0x05:
        *in = (uint8_t)(s->wel << 1);                   /* never busy */
        break;
    case 0x03:
    case 0x02:
    case 0x20:
        if (s->n <= 3) {
            s->hdr[s->n] = out;
            if (s->n == 3)
                s->addr = ((uint32_t)s->hdr[1] << 16) | ((uint32_t)s->hdr[2] << 8) | s->hdr[3];
        } else if (s->cmd == 0x03) {
            *in = s->mem[(s->addr++) & (NOR_SIZE - 1)];
        } else if (s->cmd == 0x02) {
            uint32_t a = s->addr & (NOR_SIZE - 1);
            if (!s->wel) {
                s->violations++;                        /* program without WREN */
            } else {
                if (out & ~s->mem[a])
                    s->violations++;                    /* needs an erase first */
                s->mem[a] &= out;
            }
            if (s->n - 3 > s->max_page_run)
                s->max_page_run = s->n - 3;
            /* The address wraps inside the page, like the real part. */
            s->addr = (s->addr & ~255u) | ((s->addr + 1) & 255u);
            if ((s->addr & 255u) == 0 && s->n - 3 > 0 && s->n - 3 < 256 &&
                ((a & 255u) != 255u))
                s->violations++;
        }
        break;
    }
    s->n++;
    if (s->cmd == 0x20 && s->n > 4)
        s->n = 4;
}

static void nor_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, uint32_t len)
{
    struct norsim *s = (struct norsim *)ctx;
    uint32_t i;
    for (i = 0; i < len; i++) {
        uint8_t in;
        nor_byte(s, tx ? tx[i] : 0xFF, &in);
        if (rx)
            rx[i] = in;
    }
}

static void nor_reset(void)
{
    memset(&nor, 0, sizeof(nor));
    memset(nor.mem, 0xFF, sizeof(nor.mem));
    nor.present = 1;
    nor.ops_left = -1;
}

static void nor_wait(void *ctx) { (void)ctx; }     /* the model is never busy */

/* ---- common file system exercise --------------------------------------- */
static uint8_t big[20000], back[20000];

static void exercise(kw_fs_t *fs, const kw_blockdev_t *dev)
{
    kw_file_t f;
    kw_dir_t d;
    kw_fs_dirent_t e;
    uint32_t used0 = 0, used1 = 0, total = 0, i;
    char buf[64];
    int n, files = 0, dirs = 0;

    CHECK(kw_fs_mount(fs, dev, 0) != KW_OK);            /* blank device */
    CHECK(kw_fs_open(fs, &f, "/x", KW_FS_O_RDONLY) == KW_EINVAL);  /* not mounted */
    CHECK(kw_fs_mount(fs, dev, 1) == KW_OK);            /* formats, then mounts */
    CHECK(kw_fs_usage(fs, &used0, &total) == KW_OK && total == dev->block_count);

    CHECK(kw_fs_read_file(fs, "/hello.txt", buf, sizeof(buf)) == KW_ENOENT);
    CHECK(kw_fs_write_file(fs, "/hello.txt", "hello world", 11) == KW_OK);
    memset(buf, 0, sizeof(buf));
    CHECK(kw_fs_read_file(fs, "/hello.txt", buf, sizeof(buf)) == 11);
    CHECK(strcmp(buf, "hello world") == 0);

    /* Append, seek, partial read. */
    CHECK(kw_fs_open(fs, &f, "/hello.txt", KW_FS_O_WRONLY | KW_FS_O_APPEND) == KW_OK);
    CHECK(kw_fs_write(&f, "!!", 2) == 2);
    CHECK(kw_fs_close(&f) == KW_OK);
    CHECK(kw_fs_open(fs, &f, "/hello.txt", KW_FS_O_RDONLY) == KW_OK);
    CHECK(kw_fs_size(&f) == 13);
    CHECK(kw_fs_seek(&f, 6, KW_FS_SEEK_SET) == 6);
    CHECK(kw_fs_read(&f, buf, 5) == 5 && memcmp(buf, "world", 5) == 0);
    CHECK(kw_fs_seek(&f, -2, KW_FS_SEEK_END) == 11);
    CHECK(kw_fs_read(&f, buf, 10) == 2 && memcmp(buf, "!!", 2) == 0);
    CHECK(kw_fs_read(&f, buf, 10) == 0);                /* end of file */
    CHECK(kw_fs_write(&f, "x", 1) == KW_EPERM);         /* opened read-only */
    CHECK(kw_fs_close(&f) == KW_OK);
    CHECK(kw_fs_open(fs, &f, "/hello.txt", KW_FS_O_WRONLY | KW_FS_O_CREAT | KW_FS_O_EXCL) == KW_EEXIST);

    /* Directories. */
    CHECK(kw_fs_mkdir(fs, "/mod") == KW_OK);
    CHECK(kw_fs_mkdir(fs, "/mod") == KW_EEXIST);
    CHECK(kw_fs_mkdir(fs, "/a/b") == KW_ENOENT);
    CHECK(kw_fs_write_file(fs, "/mod/one.bin", "1", 1) == KW_OK);
    CHECK(kw_fs_write_file(fs, "/mod/two.bin", "22", 2) == KW_OK);
    CHECK(kw_fs_remove(fs, "/mod") == KW_EBUSY);        /* not empty */
    CHECK(kw_fs_stat(fs, "/mod", &e) == KW_OK && e.is_dir);
    CHECK(kw_fs_stat(fs, "/mod/two.bin", &e) == KW_OK && !e.is_dir && e.size == 2);
    CHECK(kw_fs_stat(fs, "/nope", &e) == KW_ENOENT);
    CHECK(kw_fs_opendir(fs, &d, "/nope") == KW_ENOENT);
    CHECK(kw_fs_opendir(fs, &d, "/") == KW_OK);
    while ((n = kw_fs_readdir(&d, &e)) == 1) {
        if (e.is_dir)
            dirs++;
        else
            files++;
    }
    CHECK(n == 0 && dirs == 1 && files == 1);
    CHECK(kw_fs_closedir(&d) == KW_OK);
    CHECK(kw_fs_rename(fs, "/mod/one.bin", "/moved.bin") == KW_OK);
    CHECK(kw_fs_stat(fs, "/mod/one.bin", &e) == KW_ENOENT);
    CHECK(kw_fs_read_file(fs, "/moved.bin", buf, 8) == 1 && buf[0] == '1');
    CHECK(kw_fs_remove(fs, "/mod/two.bin") == KW_OK);
    CHECK(kw_fs_remove(fs, "/mod") == KW_OK);
    CHECK(kw_fs_remove(fs, "/mod") == KW_ENOENT);

    /* A file spanning many blocks, then the same data after a remount. */
    for (i = 0; i < sizeof(big); i++)
        big[i] = (uint8_t)(i * 7u + (i >> 8));
    CHECK(kw_fs_write_file(fs, "/big.dat", big, sizeof(big)) == KW_OK);
    CHECK(kw_fs_usage(fs, &used1, NULL) == KW_OK && used1 > used0);
    CHECK(kw_fs_unmount(fs) == KW_OK);
    CHECK(kw_fs_unmount(fs) == KW_EINVAL);
    CHECK(kw_fs_mount(fs, dev, 0) == KW_OK);            /* no format this time */
    memset(back, 0, sizeof(back));
    CHECK(kw_fs_read_file(fs, "/big.dat", back, sizeof(back)) == (int)sizeof(back));
    CHECK(memcmp(big, back, sizeof(big)) == 0);
    CHECK(kw_fs_read_file(fs, "/hello.txt", buf, sizeof(buf)) == 13);

    /* Fill the device: a clean error, and space comes back after delete. */
    for (i = 0; i < 400; i++) {
        snprintf(buf, sizeof(buf), "/fill%u", (unsigned)i);
        n = kw_fs_write_file(fs, buf, big, sizeof(big));
        if (n != KW_OK)
            break;
    }
    CHECK(n == KW_ENOSPC && i > 0);
    (void)kw_fs_remove(fs, buf);                        /* the partial last file */
    CHECK(kw_fs_remove(fs, "/fill0") == KW_OK);
    CHECK(kw_fs_write_file(fs, "/again", big, 4000) == KW_OK);
    memset(back, 0, 4000);
    CHECK(kw_fs_read_file(fs, "/again", back, 4000) == 4000 && memcmp(big, back, 4000) == 0);
    CHECK(kw_fs_read_file(fs, "/big.dat", back, sizeof(back)) == (int)sizeof(back) &&
          memcmp(big, back, sizeof(big)) == 0);         /* old data untouched */
}

/* ---- 1. RAM disk ------------------------------------------------------- */
static void test_ramdisk(void)
{
    static uint8_t mem[128 * 1024];
    static kw_ramdisk_t rd;
    static kw_fs_t fs;
    kw_blockdev_t bad;

    memset(mem, 0xFF, sizeof(mem));
    kw_ramdisk_init(&rd, mem, 512, sizeof(mem) / 512);
    exercise(&fs, &rd.dev);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
    bad = rd.dev;
    bad.block_size = 100;                               /* cache does not divide it */
    CHECK(kw_fs_mount(&fs, &bad, 1) == KW_EINVAL);
}

/* ---- 2. SPI NOR flash driver ------------------------------------------- */
static kw_spinor_t chip;

static void chip_setup(void)
{
    memset(&chip, 0, sizeof(chip));
    chip.select = nor_select;
    chip.xfer = nor_xfer;
    chip.wait = nor_wait;
    chip.ctx = &nor;
}

static void test_spinor(void)
{
    static kw_fs_t fs;

    nor_reset();
    nor.present = 0;                                    /* nothing on the bus */
    chip_setup();
    CHECK(kw_spinor_init(&chip, 0) == KW_EIO);

    nor_reset();
    chip_setup();
    CHECK(kw_spinor_init(&chip, 0) == KW_OK);
    CHECK(chip.size == NOR_SIZE && chip.id[0] == 0xEF);         /* size from JEDEC ID */
    CHECK(chip.dev.block_size == 4096 && chip.dev.block_count == 64);
    exercise(&fs, &chip.dev);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
    CHECK(nor.violations == 0);     /* always write-enabled, never over unerased bytes */
    CHECK(nor.programs > 100 && nor.erases > 10);
    CHECK(nor.max_page_run <= 256);
}

/* ---- 3. power loss ----------------------------------------------------- */
static void test_power_loss(void)
{
    static uint8_t baseline[NOR_SIZE];
    static kw_fs_t fs;
    static uint8_t va[200], vb[900], got[1000];
    long cut;
    int cuts = 0, saw_old = 0, saw_new = 0, finished = 0;

    memset(va, 'A', sizeof(va));
    memset(vb, 'B', sizeof(vb));
    nor_reset();
    chip_setup();
    CHECK(kw_spinor_init(&chip, 0) == KW_OK);
    CHECK(kw_fs_mount(&fs, &chip.dev, 1) == KW_OK);
    CHECK(kw_fs_write_file(&fs, "/cfg", va, sizeof(va)) == KW_OK);
    CHECK(kw_fs_write_file(&fs, "/keep", "do not lose me", 14) == KW_OK);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
    memcpy(baseline, nor.mem, NOR_SIZE);

    /* Replace /cfg, cutting power after `cut` flash operations, for every
     * possible cut point. After "reboot" the file must be entirely the old
     * or entirely the new version, and the file system must still work. */
    for (cut = 0; cut < 400 && !finished; cut++) {
        int r, n;

        memcpy(nor.mem, baseline, NOR_SIZE);
        nor.dead = 0;
        nor.wel = 0;
        nor.ops_left = -1;
        CHECK(kw_fs_mount(&fs, &chip.dev, 0) == KW_OK);
        nor.ops_left = cut;
        r = kw_fs_write_file(&fs, "/cfg", vb, sizeof(vb));
        if (r == KW_OK && !nor.dead)
            finished = 1;                               /* ran to completion */
        else
            cuts++;

        nor.dead = 0;                                   /* power back on */
        nor.wel = 0;
        nor.ops_left = -1;
        if (kw_fs_mount(&fs, &chip.dev, 0) != KW_OK) {  /* must NOT need a format */
            CHECK(!"mount after power loss");
            break;
        }
        n = kw_fs_read_file(&fs, "/cfg", got, sizeof(got));
        if (n == (int)sizeof(va) && memcmp(got, va, sizeof(va)) == 0)
            saw_old++;
        else if (n == (int)sizeof(vb) && memcmp(got, vb, sizeof(vb)) == 0)
            saw_new++;
        else
            CHECK(!"file is neither the old nor the new version");
        CHECK(kw_fs_read_file(&fs, "/keep", got, sizeof(got)) == 14 &&
              memcmp(got, "do not lose me", 14) == 0);  /* bystander intact */
        CHECK(kw_fs_write_file(&fs, "/after", "ok", 2) == KW_OK);   /* still writable */
        CHECK(kw_fs_read_file(&fs, "/after", got, 4) == 2);
        CHECK(kw_fs_unmount(&fs) == KW_OK);
    }
    CHECK(finished);
    CHECK(cuts >= 3 && saw_old >= 1 && saw_new >= 1);
    printf("(%d cut points: %d kept old, %d got new) ", cuts, saw_old, saw_new);
}

/* ---- 4. several threads on one file system ----------------------------- */
#define FS_THREADS 4
static kw_fs_t shared_fs;
static kw_thread_t fs_thr[FS_THREADS];
static uint32_t fs_stk[FS_THREADS][2048];
static kw_sem_t fs_done;
static volatile int fs_bad;

static void fs_worker(void *arg)
{
    unsigned id = (unsigned)(uintptr_t)arg, i;
    char path[24], data[300], rd[300];

    for (i = 0; i < 40; i++) {
        unsigned len = 20 + (i * 37u + id * 11u) % 250u;
        snprintf(path, sizeof(path), "/t%u_%u", id, i % 5);
        memset(data, (int)('a' + id), len);
        data[0] = (char)i;
        if (kw_fs_write_file(&shared_fs, path, data, len) != KW_OK ||
            kw_fs_read_file(&shared_fs, path, rd, sizeof(rd)) != (int)len ||
            memcmp(data, rd, len) != 0)
            fs_bad = 1;
    }
    kw_sem_give(&fs_done);
}

static void test_fs_threads(void)
{
    static uint8_t mem[96 * 1024];
    static kw_ramdisk_t rd;
    unsigned i;

    memset(mem, 0xFF, sizeof(mem));
    kw_ramdisk_init(&rd, mem, 1024, sizeof(mem) / 1024);
    kw_sem_init(&fs_done, 0, 0);
    fs_bad = 0;
    CHECK(kw_fs_mount(&shared_fs, &rd.dev, 1) == KW_OK);
    for (i = 0; i < FS_THREADS; i++)
        CHECK(kw_thread_create(&fs_thr[i], "fs", fs_worker, (void *)(uintptr_t)i,
                               fs_stk[i], sizeof(fs_stk[i]), 12, KW_AFFINITY_ANY) == KW_OK);
    for (i = 0; i < FS_THREADS; i++)
        CHECK(kw_sem_take(&fs_done, 60000) == KW_OK);
    CHECK(fs_bad == 0);
    for (i = 0; i < FS_THREADS; i++)
        CHECK(kw_thread_join(&fs_thr[i], 2000) == KW_OK);
    CHECK(kw_fs_unmount(&shared_fs) == KW_OK);
}

/* ---- 5. objects that are not open -------------------------------------- */
static uint8_t disk_a[64 * 1024], disk_b[32 * 1024];
static kw_ramdisk_t ram_a, ram_b;
static kw_fs_t fs_a, fs_b;

/* Two empty file systems, /ten with ten digits on the first one. */
static void two_disks(void)
{
    memset(disk_a, 0xFF, sizeof(disk_a));
    memset(disk_b, 0xFF, sizeof(disk_b));
    kw_ramdisk_init(&ram_a, disk_a, 512, sizeof(disk_a) / 512);
    kw_ramdisk_init(&ram_b, disk_b, 512, sizeof(disk_b) / 512);
    CHECK(kw_fs_mount(&fs_a, &ram_a.dev, 1) == KW_OK && kw_fs_mount(&fs_b, &ram_b.dev, 1) == KW_OK);
    CHECK(kw_fs_write_file(&fs_a, "/ten", "0123456789", 10) == KW_OK);
}

/* Every call on a file that is not open is refused. */
static void refused(kw_file_t *f)
{
    char c = 0;

    CHECK(kw_fs_read(f, &c, 1) == KW_EINVAL);
    CHECK(kw_fs_write(f, &c, 1) == KW_EINVAL);
    CHECK(kw_fs_seek(f, 0, KW_FS_SEEK_SET) == KW_EINVAL);
    CHECK(kw_fs_size(f) == KW_EINVAL);
    CHECK(kw_fs_sync(f) == KW_EINVAL);
    CHECK(kw_fs_close(f) == KW_EINVAL);
}

static void test_not_open(void)
{
    static kw_file_t f, g;                  /* zeroed: never opened */
    static kw_dir_t d;
    static kw_fs_t never;                   /* never mounted: its mutex must not be touched */
    kw_fs_dirent_t e;
    char c;

    refused(&f);
    CHECK(kw_fs_readdir(&d, &e) == KW_EINVAL && kw_fs_closedir(&d) == KW_EINVAL);
    CHECK(kw_fs_unmount(NULL) == KW_EINVAL && kw_fs_unmount(&never) == KW_EINVAL);
    CHECK(kw_fs_open(NULL, &f, "/ten", KW_FS_O_RDONLY) == KW_EINVAL);
    CHECK(kw_fs_open(&never, &f, "/ten", KW_FS_O_RDONLY) == KW_EINVAL);
    refused(&f);

    two_disks();
    CHECK(kw_fs_root() == NULL);
    kw_fs_set_root(&fs_a);
    CHECK(kw_fs_root() == &fs_a);
    kw_fs_set_root(NULL);
    CHECK(kw_fs_root() == NULL);

    CHECK(kw_fs_open(&fs_a, &f, "/ten", 0) == KW_EINVAL);       /* no access mode: O_RDONLY of <fcntl.h> */
    CHECK(kw_fs_open(&fs_a, &f, "/no", KW_FS_O_CREAT) == KW_EINVAL && kw_fs_stat(&fs_a, "/no", NULL) == KW_ENOENT);
    CHECK(kw_fs_open(&fs_a, &f, "/no", KW_FS_O_RDONLY) == KW_ENOENT);
    refused(&f);
    CHECK(kw_fs_open(&fs_a, &f, "/ten", KW_FS_O_RDONLY) == KW_OK && kw_fs_close(&f) == KW_OK);
    refused(&f);
    CHECK(kw_fs_opendir(&fs_a, &d, "/ten") == KW_EINVAL && kw_fs_closedir(&d) == KW_EINVAL);
    CHECK(kw_fs_opendir(&fs_a, &d, "/") == KW_OK && kw_fs_closedir(&d) == KW_OK);
    CHECK(kw_fs_readdir(&d, &e) == KW_EINVAL && kw_fs_closedir(&d) == KW_EINVAL);

    /* An object that is open stays the one it is. */
    CHECK(kw_fs_open(&fs_a, &g, "/ten", KW_FS_O_RDONLY) == KW_OK && kw_fs_open(&fs_a, &f, "/ten", KW_FS_O_RDONLY) == KW_OK);
    CHECK(kw_fs_read(&g, &c, 1) == 1 && kw_fs_open(&fs_a, &g, "/ten", KW_FS_O_RDONLY) == KW_EBUSY);
    CHECK(kw_fs_read(&g, &c, 1) == 1 && c == '1');
    CHECK(kw_fs_opendir(&fs_a, &d, "/") == KW_OK && kw_fs_opendir(&fs_a, &d, "/") == KW_EBUSY);
    CHECK(kw_fs_readdir(&d, &e) == 1);

    /* An unmount, and a mount without one, end what is open, on this file system only. */
    CHECK(kw_fs_close(&f) == KW_OK && kw_fs_open(&fs_b, &f, "/b", KW_FS_O_RDWR | KW_FS_O_CREAT) == KW_OK);
    CHECK(kw_fs_unmount(&fs_a) == KW_OK && kw_fs_unmount(&fs_a) == KW_EINVAL);
    refused(&g);
    CHECK(kw_fs_readdir(&d, &e) == KW_EINVAL && kw_fs_closedir(&d) == KW_EINVAL);
    CHECK(kw_fs_write(&f, "b", 1) == 1 && kw_fs_sync(&f) == KW_OK);
    CHECK(kw_fs_mount(&fs_b, &ram_b.dev, 0) == KW_OK);
    refused(&f);
    CHECK(kw_fs_read_file(&fs_b, "/b", &c, 1) == 1 && c == 'b');
    CHECK(kw_fs_unmount(&fs_b) == KW_OK);
}

/* ---- 6. the end of a file while another thread reads it ----------------- */
/* A device on which a read waits when somebody asks for it. */
static kw_blockdev_t gate_dev;
static kw_sem_t gate_reached, gate_open;
static volatile int gate_armed;
static kw_file_t gate_file;
static volatile int gate_result, gate_after, gate_ended;
static kw_thread_t gate_thr[2];
static uint32_t gate_stk[2][2048];

static int gate_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    if (gate_armed) {
        gate_armed = 0;
        kw_sem_give(&gate_reached);
        kw_sem_take(&gate_open, 20000);
    }
    return ram_a.dev.read(ctx, block, off, buf, size);
}

static void gate_reader(void *arg)
{
    (void)arg;
    memset(back, 0, 4000);
    gate_result = kw_fs_read(&gate_file, back, 4000);
    gate_after = kw_fs_read(&gate_file, back + 4000, 4000);     /* the closer has waited longer for the mutex */
    kw_sem_give(&fs_done);
}

static void gate_closer(void *arg)
{
    if (arg)
        gate_ended = kw_fs_purge((uintptr_t)&gate_file, (uintptr_t)(&gate_file + 1)) == 1 ? 1 : -1;
    else
        gate_ended = kw_fs_close(&gate_file) == KW_OK ? 1 : -1;
    kw_sem_give(&fs_done);
}

static void test_close_during_read(void)
{
    uintptr_t way;
    unsigned i;

    two_disks();
    CHECK(kw_fs_unmount(&fs_a) == KW_OK);
    gate_dev = ram_a.dev;
    gate_dev.read = gate_read;
    for (i = 0; i < 8000; i++)
        big[i] = (uint8_t)(i * 11u + (i >> 8));
    CHECK(kw_fs_mount(&fs_a, &gate_dev, 0) == KW_OK && kw_fs_write_file(&fs_a, "/big", big, 8000) == KW_OK);
    for (way = 0; way < 2; way++) {                             /* closed by kw_fs_close(), then by kw_fs_purge() */
        kw_sem_init(&fs_done, 0, 0);
        kw_sem_init(&gate_reached, 0, 0);
        kw_sem_init(&gate_open, 0, 0);
        gate_result = gate_after = gate_ended = 0;
        CHECK(kw_fs_open(&fs_a, &gate_file, "/big", KW_FS_O_RDONLY) == KW_OK);
        gate_armed = 1;
        CHECK(kw_thread_create(&gate_thr[0], "reader", gate_reader, NULL, gate_stk[0], sizeof(gate_stk[0]), 12,
                               KW_AFFINITY_ANY) == KW_OK);
        CHECK(kw_sem_take(&gate_reached, 20000) == KW_OK);      /* it is inside the device, with the mutex */
        CHECK(kw_thread_create(&gate_thr[1], "closer", gate_closer, (void *)way, gate_stk[1], sizeof(gate_stk[1]), 11,
                               KW_AFFINITY_ANY) == KW_OK);
        CHECK(kw_thread_sleep(20) == KW_OK);
        CHECK(gate_ended == 0 && gate_result == 0);             /* the close waits for the read */
        CHECK(kw_sem_give(&gate_open) == KW_OK);
        CHECK(kw_sem_take(&fs_done, 20000) == KW_OK && kw_sem_take(&fs_done, 20000) == KW_OK);
        CHECK(kw_thread_join(&gate_thr[0], 2000) == KW_OK && kw_thread_join(&gate_thr[1], 2000) == KW_OK);
        CHECK(gate_result == 4000 && memcmp(back, big, 4000) == 0);
        CHECK(gate_ended == 1);
        /* The second read came before or behind the close, never into the middle of it. */
        CHECK(gate_after == KW_EINVAL || (gate_after == 4000 && memcmp(back, big, 8000) == 0));
        refused(&gate_file);
    }
    CHECK(kw_fs_unmount(&fs_a) == KW_OK && kw_fs_unmount(&fs_b) == KW_OK);
}

/* ---- 7. two threads on one file ---------------------------------------- */
#define PAIR_RECORDS 400
static kw_file_t pair_file;
static volatile int pair_bad;
static uint32_t pair_seen[2][PAIR_RECORDS];

static void pair_writer(void *arg)
{
    uint32_t rec[4], i;

    for (i = 0; i < PAIR_RECORDS; i++) {
        rec[0] = (uint32_t)(uintptr_t)arg;
        rec[1] = i;
        rec[2] = ~i;
        rec[3] = i * 0x01010101u;
        if (kw_fs_write(&pair_file, rec, sizeof(rec)) != (int)sizeof(rec))
            pair_bad = 1;
    }
    kw_sem_give(&fs_done);
}

static void pair_reader(void *arg)
{
    uint32_t rec[4];
    int n;

    (void)arg;
    while ((n = kw_fs_read(&pair_file, rec, sizeof(rec))) == (int)sizeof(rec)) {
        if (rec[0] > 1 || rec[1] >= PAIR_RECORDS || rec[2] != ~rec[1] || rec[3] != rec[1] * 0x01010101u) {
            pair_bad = 1;
            break;
        }
        (void)__atomic_add_fetch(&pair_seen[rec[0]][rec[1]], 1, __ATOMIC_RELAXED);
    }
    if (n != 0)
        pair_bad = 1;
    kw_sem_give(&fs_done);
}

static void pair_run(void (*fn)(void *))
{
    uintptr_t i;

    kw_sem_init(&fs_done, 0, 0);
    for (i = 0; i < 2; i++)
        CHECK(kw_thread_create(&gate_thr[i], "pair", fn, (void *)i, gate_stk[i], sizeof(gate_stk[i]), 12,
                               KW_AFFINITY_ANY) == KW_OK);
    for (i = 0; i < 2; i++)
        CHECK(kw_sem_take(&fs_done, 60000) == KW_OK);
    for (i = 0; i < 2; i++)
        CHECK(kw_thread_join(&gate_thr[i], 2000) == KW_OK);
}

static void test_shared_file(void)
{
    uint32_t next[2] = { 0, 0 }, rec[4], i, order = 0, once = 0;

    two_disks();
    pair_bad = 0;
    CHECK(kw_fs_open(&fs_a, &pair_file, "/pair", KW_FS_O_RDWR | KW_FS_O_CREAT) == KW_OK);
    pair_run(pair_writer);
    CHECK(pair_bad == 0 && kw_fs_size(&pair_file) == 2 * PAIR_RECORDS * (int)sizeof(rec));

    /* One position for both: every record is there, whole, in the order of its writer. */
    CHECK(kw_fs_seek(&pair_file, 0, KW_FS_SEEK_SET) == 0);
    for (i = 0; i < 2 * PAIR_RECORDS && kw_fs_read(&pair_file, rec, sizeof(rec)) == (int)sizeof(rec); i++)
        order += rec[0] < 2 && rec[1] == next[rec[0]]++ && rec[2] == ~rec[1];
    CHECK(order == 2 * PAIR_RECORDS);

    /* And every record goes to one of two readers. */
    CHECK(kw_fs_seek(&pair_file, 0, KW_FS_SEEK_SET) == 0);
    memset(pair_seen, 0, sizeof(pair_seen));
    pair_run(pair_reader);
    for (i = 0; i < 2 * PAIR_RECORDS; i++)
        once += pair_seen[i / PAIR_RECORDS][i % PAIR_RECORDS] == 1;
    CHECK(pair_bad == 0 && once == 2 * PAIR_RECORDS);
    CHECK(kw_fs_close(&pair_file) == KW_OK);
    CHECK(kw_fs_unmount(&fs_a) == KW_OK && kw_fs_unmount(&fs_b) == KW_OK);
}

/* ---- 8. purge ---------------------------------------------------------- */
/* The memory of a module, with objects of its own, and the neighbours behind and in front of it. */
struct module_block {
    kw_file_t f[3];
    kw_dir_t d[2];
};
static struct { kw_file_t before; struct module_block module; kw_file_t behind; } mem;
#define MODULE_LO ((uintptr_t)&mem.module)
#define MODULE_HI ((uintptr_t)(&mem.module + 1))

static void test_purge(void)
{
    struct module_block *m = &mem.module;
    kw_fs_dirent_t e;
    char buf[16];

    CHECK(kw_fs_purge(0, UINTPTR_MAX) == 0);                    /* nothing is mounted */
    two_disks();
    memset(&mem, 0, sizeof(mem));
    CHECK(kw_fs_open(&fs_a, &mem.before, "/ten", KW_FS_O_RDONLY) == KW_OK);
    CHECK(kw_fs_open(&fs_a, &m->f[0], "/new", KW_FS_O_WRONLY | KW_FS_O_CREAT) == KW_OK);
    CHECK(kw_fs_open(&fs_a, &mem.behind, "/log", KW_FS_O_RDWR | KW_FS_O_CREAT) == KW_OK);
    CHECK(kw_fs_open(&fs_b, &m->f[1], "/new", KW_FS_O_WRONLY | KW_FS_O_CREAT) == KW_OK);
    CHECK(kw_fs_open(&fs_a, &m->f[2], "/ten", KW_FS_O_RDONLY) == KW_OK && kw_fs_close(&m->f[2]) == KW_OK);
    CHECK(kw_fs_opendir(&fs_a, &m->d[0], "/") == KW_OK && kw_fs_opendir(&fs_b, &m->d[1], "/") == KW_OK);
    CHECK(kw_fs_readdir(&m->d[0], &e) == 1);
    CHECK(kw_fs_write(&m->f[0], "from a", 6) == 6 && kw_fs_write(&m->f[1], "from b", 6) == 6);
    CHECK(kw_fs_read(&mem.before, buf, 4) == 4 && kw_fs_write(&mem.behind, "log", 3) == 3);
    CHECK(kw_fs_stat(&fs_a, "/new", &e) == KW_OK && e.size == 0);           /* not committed yet */

    CHECK(kw_fs_purge(MODULE_HI, MODULE_LO) == 0 && kw_fs_purge(MODULE_LO, MODULE_LO) == 0);
    CHECK(kw_fs_purge(MODULE_LO, MODULE_HI) == 4);              /* two files and two directories, the closed file not */
    CHECK(kw_fs_purge(MODULE_LO, MODULE_HI) == 0);
    refused(&m->f[0]);
    CHECK(kw_fs_readdir(&m->d[1], &e) == KW_EINVAL);

    /* The heap gives the memory to somebody else, and nobody follows a list into it. */
    memset(m, 0x5A, sizeof(*m));
    CHECK(kw_fs_mkdir(&fs_a, "/dir") == KW_OK && kw_fs_mkdir(&fs_b, "/dir") == KW_OK);
    CHECK(kw_fs_read_file(&fs_a, "/new", buf, sizeof(buf)) == 6 && memcmp(buf, "from a", 6) == 0);
    CHECK(kw_fs_read_file(&fs_b, "/new", buf, sizeof(buf)) == 6 && memcmp(buf, "from b", 6) == 0);

    /* The neighbours have kept their files and positions. */
    CHECK(kw_fs_read(&mem.before, buf, sizeof(buf)) == 6 && memcmp(buf, "456789", 6) == 0);
    CHECK(kw_fs_write(&mem.behind, "book", 4) == 4 && kw_fs_close(&mem.behind) == KW_OK && kw_fs_close(&mem.before) == KW_OK);
    CHECK(kw_fs_read_file(&fs_a, "/log", buf, sizeof(buf)) == 7 && memcmp(buf, "logbook", 7) == 0);
    CHECK(kw_fs_unmount(&fs_a) == KW_OK && kw_fs_unmount(&fs_b) == KW_OK);
}

/* ---- 9. power loss with open files, up to the end of a purge ------------- */
/* A module replaces /cfg and appends to /log, commits a part of the log, and is unloaded. The power fails at every
 * possible flash operation of that. */
static void test_purge_power_loss(void)
{
    static uint8_t baseline[NOR_SIZE], vb[300], got[400];
    static kw_fs_t fs;
    struct module_block *m = &mem.module;
    long cut;
    int cuts = 0, finished = 0, saw_old = 0, saw_new = 0, saw_part = 0, saw_all = 0;

    memset(vb, 'B', sizeof(vb));
    nor_reset();
    chip_setup();
    CHECK(kw_spinor_init(&chip, 0) == KW_OK && kw_fs_mount(&fs, &chip.dev, 1) == KW_OK);
    CHECK(kw_fs_write_file(&fs, "/cfg", "old", 3) == KW_OK && kw_fs_write_file(&fs, "/log", "one,", 4) == KW_OK);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
    memcpy(baseline, nor.mem, NOR_SIZE);

    for (cut = 0; cut < 400 && !finished; cut++) {
        int synced, n;

        memcpy(nor.mem, baseline, NOR_SIZE);
        CHECK(kw_fs_mount(&fs, &chip.dev, 0) == KW_OK);
        memset(&mem, 0, sizeof(mem));
        CHECK(kw_fs_open(&fs, &m->f[0], "/cfg", KW_FS_O_WRONLY | KW_FS_O_TRUNC) == KW_OK);
        CHECK(kw_fs_open(&fs, &m->f[1], "/log", KW_FS_O_WRONLY | KW_FS_O_APPEND) == KW_OK);
        CHECK(kw_fs_opendir(&fs, &m->d[0], "/") == KW_OK);
        nor.ops_left = cut;
        (void)kw_fs_write(&m->f[0], vb, sizeof(vb));
        (void)kw_fs_write(&m->f[1], "two,", 4);
        synced = kw_fs_sync(&m->f[1]) == KW_OK && !nor.dead;
        (void)kw_fs_write(&m->f[1], "three", 5);
        CHECK(kw_fs_purge(MODULE_LO, MODULE_HI) == 3);          /* also when the device is dead */
        CHECK(kw_fs_close(&m->f[0]) == KW_EINVAL && kw_fs_closedir(&m->d[0]) == KW_EINVAL);
        finished = !nor.dead;
        cuts += nor.dead;

        nor.dead = 0;                                           /* power back on */
        nor.wel = 0;
        nor.ops_left = -1;
        memset(m, 0x5A, sizeof(*m));
        if (kw_fs_mount(&fs, &chip.dev, 0) != KW_OK) {
            CHECK(!"mount after power loss");
            break;
        }
        n = kw_fs_read_file(&fs, "/cfg", got, sizeof(got));
        if (n == 3 && memcmp(got, "old", 3) == 0)
            saw_old++;
        else if (n == (int)sizeof(vb) && memcmp(got, vb, sizeof(vb)) == 0)
            saw_new++;
        else
            CHECK(!"/cfg is neither old nor new");
        n = kw_fs_read_file(&fs, "/log", got, sizeof(got));
        CHECK(n >= 4 && memcmp(got, "one,two,three", (size_t)n) == 0 && (n == 4 || n == 8 || n == 13));
        CHECK(!synced || n >= 8);                               /* what was committed stays */
        CHECK(!finished || n == 13);
        saw_part += n == 8;
        saw_all += n == 13;
        CHECK(kw_fs_write_file(&fs, "/after", "ok", 2) == KW_OK && kw_fs_unmount(&fs) == KW_OK);
    }
    CHECK(finished && cuts >= 5 && saw_old >= 1 && saw_new >= 1 && saw_part >= 1 && saw_all >= 1);
    CHECK(nor.violations == 0);
    printf("(%d cut points) ", cuts);
}

KW_TESTS_BEGIN
    KW_TEST_NAMED("test_fs_ramdisk", test_ramdisk)
    KW_TEST_NAMED("test_fs_spinor", test_spinor)
    KW_TEST_NAMED("test_fs_power_loss", test_power_loss)
    KW_TEST_NAMED("test_fs_threads", test_fs_threads)
    KW_TEST_NAMED("test_fs_not_open", test_not_open)
    KW_TEST_NAMED("test_fs_close_during_read", test_close_during_read)
    KW_TEST_NAMED("test_fs_shared_file", test_shared_file)
    KW_TEST_NAMED("test_fs_purge", test_purge)
    KW_TEST_NAMED("test_fs_purge_power_loss", test_purge_power_loss)
KW_TESTS_END
