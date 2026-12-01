/* kw-rtos file system tests (host): littlefs through kw_fs on a RAM disk
 * and on a simulated SPI NOR flash chip, including power cuts. */
#include <stdio.h>
#include <string.h>
#include "kw/kw.h"
#include "kw/kw_fs.h"

static int *g_checks, *g_failures;
#define CHECK(cond) do { \
        (*g_checks)++; \
        if (!(cond)) { \
            (*g_failures)++; \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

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
    kw_dirent_t e;
    uint32_t used0 = 0, used1 = 0, total = 0, i;
    char buf[64];
    int n, files = 0, dirs = 0;

    CHECK(kw_fs_mount(fs, dev, 0) != KW_OK);            /* blank device */
    CHECK(kw_fs_open(fs, &f, "/x", KW_O_RDONLY) == KW_EINVAL);  /* not mounted */
    CHECK(kw_fs_mount(fs, dev, 1) == KW_OK);            /* formats, then mounts */
    CHECK(kw_fs_usage(fs, &used0, &total) == KW_OK && total == dev->block_count);

    CHECK(kw_fs_read_file(fs, "/hello.txt", buf, sizeof(buf)) == KW_ENOENT);
    CHECK(kw_fs_write_file(fs, "/hello.txt", "hello world", 11) == KW_OK);
    memset(buf, 0, sizeof(buf));
    CHECK(kw_fs_read_file(fs, "/hello.txt", buf, sizeof(buf)) == 11);
    CHECK(strcmp(buf, "hello world") == 0);

    /* Append, seek, partial read. */
    CHECK(kw_fs_open(fs, &f, "/hello.txt", KW_O_WRONLY | KW_O_APPEND) == KW_OK);
    CHECK(kw_fs_write(&f, "!!", 2) == 2);
    CHECK(kw_fs_close(&f) == KW_OK);
    CHECK(kw_fs_open(fs, &f, "/hello.txt", KW_O_RDONLY) == KW_OK);
    CHECK(kw_fs_size(&f) == 13);
    CHECK(kw_fs_seek(&f, 6, KW_SEEK_SET) == 6);
    CHECK(kw_fs_read(&f, buf, 5) == 5 && memcmp(buf, "world", 5) == 0);
    CHECK(kw_fs_seek(&f, -2, KW_SEEK_END) == 11);
    CHECK(kw_fs_read(&f, buf, 10) == 2 && memcmp(buf, "!!", 2) == 0);
    CHECK(kw_fs_read(&f, buf, 10) == 0);                /* end of file */
    CHECK(kw_fs_write(&f, "x", 1) == KW_EPERM);         /* opened read-only */
    CHECK(kw_fs_close(&f) == KW_OK);
    CHECK(kw_fs_open(fs, &f, "/hello.txt", KW_O_WRONLY | KW_O_CREAT | KW_O_EXCL) == KW_EEXIST);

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

void test_fs_all(int *checks, int *failures);
void test_fs_all(int *checks, int *failures)
{
    static const struct { const char *name; void (*fn)(void); } tests[] = {
        { "test_fs_ramdisk", test_ramdisk },
        { "test_fs_spinor", test_spinor },
        { "test_fs_power_loss", test_power_loss },
        { "test_fs_threads", test_fs_threads },
    };
    unsigned i;

    g_checks = checks;
    g_failures = failures;
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        int f0 = *failures;
        printf("%-28s", tests[i].name);
        fflush(stdout);
        tests[i].fn();
        printf("%s\n", *failures == f0 ? "ok" : "FAILED");
    }
}
