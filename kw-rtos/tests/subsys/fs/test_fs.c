/* kw-rtos file system tests (host): littlefs through kw_fs on a RAM disk
 * and on a simulated SPI NOR flash chip, including power cuts.
 * kw-rtos 파일 시스템 호스트 테스트다. RAM 디스크와 모의 SPI NOR 플래시 칩에서 kw_fs를 통해 littlefs를 사용하며 전원 차단도
 * 시험한다. */
#include "kw_test.h"
#include <kw/kw_fs.h>
#include <kw/kw_shell.h>
#include <kw/spinor.h>
#include "spi_nor_model.h"

static struct norsim nor;               /* the chip: tests/models/spi_nor_model.c
                                         * 칩 모델은 tests/models/spi_nor_model.c에 있다 */

static void nor_wait(void *ctx) { (void)ctx; }     /* the model is never busy / 모델은 항상 사용 가능하다 */

/* ---- common file system exercise ---------------------------------------
 * 공통 파일 시스템 테스트 */
static uint8_t big[20000], back[20000];

/* No thread has the mutex of `fs`. It is recursive: a call that keeps it on its way out stops the other threads only, so
 * this thread has to look. Used after calls that end early, with no other thread on `fs`.
 * 어떤 스레드도 `fs`의 mutex를 보유하지 않아야 한다. 재귀 mutex이므로 호출이 끝날 때 놓지 않아도 다른 스레드만 막힌다. 따라서
 * 이 스레드가 직접 확인해야 한다. 조기 종료한 호출 뒤에 다른 스레드가 `fs`를 사용하지 않을 때 쓴다. */
static int given_back(const kw_fs_t *fs) { return fs->lock.owner == NULL && fs->lock.nest == 0; }

static void exercise(kw_fs_t *fs, const kw_blockdev_t *dev)
{
    kw_file_t f;
    kw_dir_t d;
    kw_fs_dirent_t e;
    uint32_t used0 = 0, used1 = 0, total = 0, i;
    char buf[64];
    int n, files = 0, dirs = 0;

    CHECK(kw_fs_mount(fs, dev) != KW_OK);            /* blank device / 빈 장치 */
    CHECK(kw_fs_open(fs, &f, "/x", KW_FS_O_RDONLY) == KW_EINVAL);  /* not mounted / 마운트되지 않음 */
    CHECK(kw_fs_format(fs, dev) == KW_OK && kw_fs_mount(fs, dev) == KW_OK);
    CHECK(kw_fs_usage(fs, &used0, &total) == KW_OK && total == dev->block_count);

    CHECK(kw_fs_read_file(fs, "/hello.txt", buf, sizeof(buf)) == KW_ENOENT);
    CHECK(kw_fs_write_file(fs, "/hello.txt", "hello world", 11) == KW_OK);
    memset(buf, 0, sizeof(buf));
    CHECK(kw_fs_read_file(fs, "/hello.txt", buf, sizeof(buf)) == 11);
    CHECK(strcmp(buf, "hello world") == 0);

    /* Append, seek, partial read.
     * 이어 쓰기, 위치 이동, 부분 읽기. */
    CHECK(kw_fs_open(fs, &f, "/hello.txt", KW_FS_O_WRONLY | KW_FS_O_APPEND) == KW_OK);
    CHECK(kw_fs_write(&f, "!!", 2) == 2);
    CHECK(kw_fs_close(&f) == KW_OK);
    CHECK(kw_fs_open(fs, &f, "/hello.txt", KW_FS_O_RDONLY) == KW_OK);
    CHECK(kw_fs_size(&f) == 13);
    CHECK(kw_fs_seek(&f, 6, KW_FS_SEEK_SET) == 6);
    CHECK(kw_fs_read(&f, buf, 5) == 5 && memcmp(buf, "world", 5) == 0);
    CHECK(kw_fs_seek(&f, -2, KW_FS_SEEK_END) == 11);
    CHECK(kw_fs_read(&f, buf, 10) == 2 && memcmp(buf, "!!", 2) == 0);
    CHECK(kw_fs_read(&f, buf, 10) == 0);                /* end of file / 파일 끝 */
    CHECK(kw_fs_write(&f, "x", 1) == KW_EPERM);         /* opened read-only / 읽기 전용으로 열었다 */
    CHECK(given_back(fs));
    CHECK(kw_fs_close(&f) == KW_OK);
    CHECK(kw_fs_open(fs, &f, "/hello.txt", KW_FS_O_WRONLY) == KW_OK && kw_fs_read(&f, buf, 1) == KW_EPERM);
    CHECK(given_back(fs));
    CHECK(kw_fs_close(&f) == KW_OK);
    CHECK(kw_fs_open(fs, &f, "/hello.txt", KW_FS_O_WRONLY | KW_FS_O_CREAT | KW_FS_O_EXCL) == KW_EEXIST);

    /* Directories.
     * 디렉터리. */
    CHECK(kw_fs_mkdir(fs, "/mod") == KW_OK);
    CHECK(kw_fs_mkdir(fs, "/mod") == KW_EEXIST);
    CHECK(kw_fs_mkdir(fs, "/a/b") == KW_ENOENT);
    CHECK(kw_fs_write_file(fs, "/mod/one.bin", "1", 1) == KW_OK);
    CHECK(kw_fs_write_file(fs, "/mod/two.bin", "22", 2) == KW_OK);
    CHECK(kw_fs_remove(fs, "/mod") == KW_EBUSY);        /* not empty / 비어 있지 않다 */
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

    /* A file spanning many blocks, then the same data after a remount.
     * 여러 블록에 걸친 파일을 쓰고 다시 마운트한 뒤 같은 데이터인지 확인한다. */
    for (i = 0; i < sizeof(big); i++)
        big[i] = (uint8_t)(i * 7u + (i >> 8));
    CHECK(kw_fs_write_file(fs, "/big.dat", big, sizeof(big)) == KW_OK);
    CHECK(kw_fs_usage(fs, &used1, NULL) == KW_OK && used1 > used0);
    CHECK(kw_fs_unmount(fs) == KW_OK);
    CHECK(kw_fs_unmount(fs) == KW_EINVAL);
    CHECK(kw_fs_mount(fs, dev) == KW_OK);
    memset(back, 0, sizeof(back));
    CHECK(kw_fs_read_file(fs, "/big.dat", back, sizeof(back)) == (int)sizeof(back));
    CHECK(memcmp(big, back, sizeof(big)) == 0);
    CHECK(kw_fs_read_file(fs, "/hello.txt", buf, sizeof(buf)) == 13);

    /* Fill the device: a clean error, and space comes back after delete.
     * 장치를 가득 채우면 오류를 정상적으로 반환하고 삭제하면 공간이 돌아온다. */
    for (i = 0; i < 400; i++) {
        snprintf(buf, sizeof(buf), "/fill%u", (unsigned)i);
        n = kw_fs_write_file(fs, buf, big, sizeof(big));
        if (n != KW_OK)
            break;
    }
    CHECK(n == KW_ENOSPC && i > 0);
    (void)kw_fs_remove(fs, buf);                        /* the partial last file / 일부만 쓴 마지막 파일 */
    CHECK(kw_fs_remove(fs, "/fill0") == KW_OK);
    CHECK(kw_fs_write_file(fs, "/again", big, 4000) == KW_OK);
    memset(back, 0, 4000);
    CHECK(kw_fs_read_file(fs, "/again", back, 4000) == 4000 && memcmp(big, back, 4000) == 0);
    CHECK(kw_fs_read_file(fs, "/big.dat", back, sizeof(back)) == (int)sizeof(back) &&
          memcmp(big, back, sizeof(big)) == 0);         /* old data untouched / 기존 데이터는 그대로다 */
    CHECK(given_back(fs));
}

/* ---- 1. RAM disk -------------------------------------------------------
 * 1. RAM 디스크 */
static void test_ramdisk(void)
{
    static uint8_t mem[128 * 1024];
    static kw_ramdisk_t rd;
    static kw_fs_t fs;
    kw_blockdev_t bad;

    memset(mem, 0xFF, sizeof(mem));
    CHECK(kw_ramdisk_init(&rd, mem, sizeof(mem), 512, sizeof(mem) / 512) == KW_OK);
    exercise(&fs, &rd.dev);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
    bad = rd.dev;
    bad.block_size = 100;                               /* cache does not divide it / 캐시 크기로 나누어떨어지지 않는다 */
    CHECK(kw_fs_mount(&fs, &bad) == KW_EINVAL && kw_fs_format(&fs, &bad) == KW_EINVAL);
}

/* A mount that fails has written nothing: whether the medium is blank or holds data that this firmware cannot read, only the
 * application knows. Nor does one that succeeds.
 * 실패한 마운트는 아무것도 쓰지 않는다. 매체가 비었는지, 이 펌웨어가 읽지 못하는 자료가 있는지는 애플리케이션만 안다. 성공한
 * 마운트도 쓰지 않는다. */
static kw_ramdisk_t quiet;
static uint32_t quiet_writes;
static int quiet_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    return quiet.dev.read(ctx, block, off, buf, size);
}
static int quiet_prog(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size)
{
    quiet_writes++;
    return quiet.dev.prog(ctx, block, off, buf, size);
}
static int quiet_erase(void *ctx, uint32_t block)
{
    quiet_writes++;
    return quiet.dev.erase(ctx, block);
}
static void test_mount_writes_nothing(void)
{
    enum { BLANK_FF, BLANK_00, FOREIGN, NO_SUPERBLOCK, SMALLER, GOOD, KINDS };
    static uint8_t mem[32 * 512], before[sizeof(mem)];
    static kw_fs_t fs;
    kw_blockdev_t dev;
    uint32_t kind, i;

    CHECK(kw_ramdisk_init(&quiet, mem, sizeof(mem), 512, 32) == KW_OK);
    for (kind = 0; kind < KINDS; kind++) {
        dev = quiet.dev;
        dev.read = quiet_read;
        dev.prog = quiet_prog;
        dev.erase = quiet_erase;
        memset(mem, kind == BLANK_00 ? 0 : 0xFF, sizeof(mem));
        if (kind == FOREIGN)
            for (i = 0; i < sizeof(mem); i++)
                mem[i] = (uint8_t)(i * 13u + (i >> 8));
        if (kind >= NO_SUPERBLOCK) {
            CHECK(kw_fs_format(&fs, &dev) == KW_OK && kw_fs_mount(&fs, &dev) == KW_OK);
            CHECK(kw_fs_write_file(&fs, "/f", "kept", 4) == KW_OK && kw_fs_unmount(&fs) == KW_OK);
        }
        if (kind == NO_SUPERBLOCK)
            for (i = 0; i < 2u * 512u; i += 16u)        /* blocks 0 and 1: both copies / 블록 0과 1의 두 사본 모두 */
                mem[i] ^= 0x55u;
        if (kind == SMALLER)
            dev.block_count = 16;
        memcpy(before, mem, sizeof(mem));
        quiet_writes = 0;
        CHECK(kw_fs_mount(&fs, &dev) == (kind == GOOD ? KW_OK : KW_EIO));
        CHECK(quiet_writes == 0 && memcmp(mem, before, sizeof(mem)) == 0);
        CHECK(kw_fs_unmount(&fs) == (kind == GOOD ? KW_OK : KW_EINVAL));
        CHECK(quiet_writes == 0 && memcmp(mem, before, sizeof(mem)) == 0);
    }
}

/* A request that leaves the disk or its block is refused and touches nothing. 1 << 23 blocks of 512 bytes are 4 GiB: in 32 bits
 * that number stands for block 0.
 * 디스크나 블록 경계를 벗어나는 요청은 아무것도 건드리지 않고 거부한다. 512바이트 블록 1 << 23개는 4 GiB다. 32비트에서는 이
 * 값이 블록 0을 가리킨다. */
static void test_ramdisk_range(void)
{
    static const uint32_t blocks[] = { 4u, 5u, 1u << 23, (1u << 23) + 1u, 0x80000000u, 0xFFFFFFFFu };
    static const uint32_t parts[][2] = { { 0, 513 }, { 1, 512 }, { 512, 1 }, { 513, 0 }, { 0xFFFFFFFFu, 2 }, { 2, 0xFFFFFFFFu } };
    static uint8_t mem[6 * 512], buf[1024];
    kw_ramdisk_t rd;
    uint32_t i, changed = 0;

    memset(mem, 0x5A, sizeof(mem));
    CHECK(kw_ramdisk_init(&rd, mem + 512, 4 * 512, 512, 4) == KW_OK);
    for (i = 0; i < sizeof(blocks) / sizeof(blocks[0]); i++) {
        CHECK(rd.dev.erase(rd.dev.ctx, blocks[i]) == KW_EINVAL);
        CHECK(rd.dev.prog(rd.dev.ctx, blocks[i], 0, buf, 16) == KW_EINVAL);
        CHECK(rd.dev.read(rd.dev.ctx, blocks[i], 0, buf, 16) == KW_EINVAL);
    }
    for (i = 0; i < sizeof(parts) / sizeof(parts[0]); i++) {
        CHECK(rd.dev.prog(rd.dev.ctx, 1, parts[i][0], buf, parts[i][1]) == KW_EINVAL);
        CHECK(rd.dev.read(rd.dev.ctx, 1, parts[i][0], buf, parts[i][1]) == KW_EINVAL);
    }
    for (i = 0; i < sizeof(mem); i++)
        changed += mem[i] != 0x5A;
    for (i = 0; i < sizeof(buf); i++)
        changed += buf[i] != 0;
    CHECK(changed == 0);
    CHECK(rd.dev.erase(rd.dev.ctx, 3) == 0 && mem[4 * 512 + 511] == 0xFF && mem[5 * 512] == 0x5A);
    CHECK(rd.dev.prog(rd.dev.ctx, 3, 511, buf, 1) == 0 && rd.dev.read(rd.dev.ctx, 3, 0, buf, 512) == 0 && buf[510] == 0xFF && buf[511] == 0);
}

/* More bytes than a file can have. Position + size goes round in 32 bits, so littlefs would take them and read far behind buf.
 * 파일에 들어갈 수 있는 것보다 많은 바이트다. 위치 + 크기가 32비트에서 오버플로하므로 littlefs가 요청을 받아 buf 끝을 한참
 * 넘어 읽게 된다. */
static void test_write_too_long(void)
{
    static uint8_t mem[32 * 512];
    static kw_ramdisk_t rd;
    static kw_fs_t fs;
    kw_file_t f;
    char got[8];

    CHECK(kw_ramdisk_init(&rd, mem, sizeof(mem), 512, 32) == KW_OK);
    CHECK(kw_fs_format(&fs, &rd.dev) == KW_OK && kw_fs_mount(&fs, &rd.dev) == KW_OK && kw_fs_write_file(&fs, "/f", "kept", 4) == KW_OK);
    CHECK(kw_fs_write_file(&fs, "/f", "x", 0x80000000u) == KW_EINVAL && kw_fs_write_file(&fs, "/f", "x", 0xFFFFFFFFu) == KW_EINVAL);
    CHECK(kw_fs_read_file(&fs, "/f", got, sizeof(got)) == 4 && memcmp(got, "kept", 4) == 0);     /* not even cut to 0
         * 길이를 0으로 줄이지도 않는다 */
    CHECK(kw_fs_open(&fs, &f, "/f", KW_FS_O_WRONLY | KW_FS_O_APPEND) == KW_OK);
    CHECK(kw_fs_write(&f, "!", 0x80000000u) == KW_EINVAL && given_back(&fs));
    CHECK(kw_fs_write(&f, "!", 0xFFFFFFFEu) == KW_EINVAL && given_back(&fs));
    CHECK(kw_fs_write(&f, "!", 1) == 1 && kw_fs_close(&f) == KW_OK);
    CHECK(kw_fs_read_file(&fs, "/f", got, sizeof(got)) == 5 && memcmp(got, "kept!", 5) == 0);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
}

/* put with a size that does not fit 32 bits: 4294967297 is 1 there, and the rest of the file would run as commands.
 * 32비트에 들어가지 않는 크기의 put이다. 4294967297은 32비트에서 1이 되고 파일의 나머지가 명령으로 실행될 수 있다. */
static char said[512];
static uint32_t said_len;
static void say(void *ctx, char c)
{
    (void)ctx;
    if (said_len < sizeof(said) - 1u)
        said[said_len++] = c;
}
static const char *type(kw_shell_t *sh, const char *line)
{
    said_len = 0;
    memset(said, 0, sizeof(said));
    while (*line)
        kw_shell_feed(sh, *line++);
    return said;
}
static void test_put_size(void)
{
    static const kw_shell_io_t io = { .putc = say };
    static uint8_t mem[32 * 512];
    static kw_ramdisk_t rd;
    static kw_fs_t fs;
    static kw_shell_t sh;
    char got[8];

    CHECK(kw_ramdisk_init(&rd, mem, sizeof(mem), 512, 32) == KW_OK);
    CHECK(kw_fs_format(&fs, &rd.dev) == KW_OK && kw_fs_mount(&fs, &rd.dev) == KW_OK && kw_fs_write_file(&fs, "/keep", "kept", 4) == KW_OK);
    CHECK(kw_fs_shell_init(&fs) == KW_OK);
    kw_shell_init(&sh, &io);
    CHECK(strstr(type(&sh, "put /new 4294967297\nArm /keep\n"), "usage: put") != NULL);
    CHECK(kw_fs_stat(&fs, "/keep", NULL) == KW_OK && kw_fs_stat(&fs, "/new", NULL) == KW_ENOENT);
    CHECK(strstr(type(&sh, "put /new 4294967296\n"), "usage: put") && strstr(type(&sh, "put /new 99999999999\n"), "usage: put"));
    CHECK(strstr(type(&sh, "put /new 3\nabc"), "ok") != NULL);
    CHECK(kw_fs_read_file(&fs, "/new", got, sizeof(got)) == 3 && memcmp(got, "abc", 3) == 0);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
}

/* df of 4 GiB and more: bytes do not fit 32 bits. The device holds its first blocks only and is blank behind them.
 * 4 GiB 이상에서 df를 검사한다. 바이트 수가 32비트에 들어가지 않는다. 장치는 첫 몇 블록만 보관하고 그 뒤는 비어 있다. */
static uint8_t huge_mem[8 * 4096];
static int huge_read(void *ctx, uint32_t block, uint32_t off, void *buf, uint32_t size)
{
    (void)ctx;
    if (block < 8)
        memcpy(buf, huge_mem + block * 4096u + off, size);
    else
        memset(buf, 0xFF, size);
    return 0;
}
static int huge_prog(void *ctx, uint32_t block, uint32_t off, const void *buf, uint32_t size)
{
    (void)ctx;
    if (block >= 8)
        return KW_EIO;
    memcpy(huge_mem + block * 4096u + off, buf, size);
    return 0;
}
static int huge_erase(void *ctx, uint32_t block)
{
    (void)ctx;
    if (block < 8)
        memset(huge_mem + block * 4096u, 0xFF, 4096);
    return 0;
}
static void test_df_of_much(void)
{
    static const kw_shell_io_t io = { .putc = say };
    static const struct { uint32_t blocks; const char *text; } row[] = {
        { 64, "8192 of 262144 bytes used (2 of 64 blocks of 4096)" },
        { 0xFFFFFu, "8192 of 4294963200 bytes used (2 of 1048575 blocks of 4096)" },    /* the most that has 32 bits
             * 32비트 최댓값 */
        { 0x100000u, "8 of 4194304 KiB used (2 of 1048576 blocks of 4096)" },
        { 0x780000u, "8 of 31457280 KiB used (2 of 7864320 blocks of 4096)" } };        /* 30 GiB / 크기 30 GiB */
    static kw_fs_t fs;
    static kw_shell_t sh;
    uint32_t i;

    kw_shell_init(&sh, &io);
    for (i = 0; i < sizeof(row) / sizeof(row[0]); i++) {
        const kw_blockdev_t dev = { .read = huge_read, .prog = huge_prog, .erase = huge_erase, .read_size = 16, .prog_size = 16,
                                    .block_size = 4096, .block_count = row[i].blocks };

        memset(huge_mem, 0xFF, sizeof(huge_mem));
        CHECK(kw_fs_format(&fs, &dev) == KW_OK && kw_fs_mount(&fs, &dev) == KW_OK && kw_fs_shell_init(&fs) == KW_OK);
        CHECK(strstr(type(&sh, "df\n"), row[i].text) != NULL);
        CHECK(kw_fs_unmount(&fs) == KW_OK);
    }
}

/* ---- 2. SPI NOR flash driver -------------------------------------------
 * 2. SPI NOR 플래시 드라이버 */
static kw_spinor_t chip;

static void chip_setup(void)
{
    memset(&chip, 0, sizeof(chip));
    chip.select = norsim_select;
    chip.xfer = norsim_xfer;
    chip.wait = nor_wait;
    chip.ctx = &nor;
}

static void test_spinor(void)
{
    static kw_fs_t fs;

    norsim_reset(&nor);
    nor.present = 0;                                    /* nothing on the bus / 버스에 아무것도 없다 */
    chip_setup();
    CHECK(kw_spinor_init(&chip, 0) == KW_EIO);

    norsim_reset(&nor);
    chip_setup();
    CHECK(kw_spinor_init(&chip, 0) == KW_OK);
    CHECK(chip.size == NOR_SIZE && chip.id[0] == 0xEF);         /* size from JEDEC ID / JEDEC ID에서 얻은 크기 */
    CHECK(chip.dev.block_size == 4096 && chip.dev.block_count == 64);
    exercise(&fs, &chip.dev);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
    CHECK(nor.violations == 0);     /* always write-enabled, never over unerased bytes
                                     * 항상 쓰기가 허용된 상태이며 지우지 않은 바이트에 덮어쓰지 않는다 */
    CHECK(nor.programs > 100 && nor.erases > 10);
    CHECK(nor.max_page_run <= 256);
}

/* ---- 3. power loss -----------------------------------------------------
 * 3. 전원 차단 */
static void test_power_loss(void)
{
    static uint8_t baseline[NOR_SIZE];
    static kw_fs_t fs;
    static uint8_t va[200], vb[900], got[1000];
    long cut;
    int cuts = 0, saw_old = 0, saw_new = 0, finished = 0;

    memset(va, 'A', sizeof(va));
    memset(vb, 'B', sizeof(vb));
    norsim_reset(&nor);
    chip_setup();
    CHECK(kw_spinor_init(&chip, 0) == KW_OK);
    CHECK(kw_fs_format(&fs, &chip.dev) == KW_OK && kw_fs_mount(&fs, &chip.dev) == KW_OK);
    CHECK(kw_fs_write_file(&fs, "/cfg", va, sizeof(va)) == KW_OK);
    CHECK(kw_fs_write_file(&fs, "/keep", "do not lose me", 14) == KW_OK);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
    memcpy(baseline, nor.mem, NOR_SIZE);

    /* Replace /cfg, cutting power after `cut` flash operations, for every
     * possible cut point. After "reboot" the file must be entirely the old
     * or entirely the new version, and the file system must still work.
     * /cfg를 교체하면서 가능한 모든 중단 지점에 대해 플래시 작업 `cut`회 뒤에 전원을 끊는다. "재부팅" 후 파일은 온전한 이전
     * 버전이나 새 버전이어야 하고 파일 시스템은 계속 동작해야 한다. */
    for (cut = 0; cut < 400 && !finished; cut++) {
        int r, n;

        memcpy(nor.mem, baseline, NOR_SIZE);
        nor.dead = 0;
        nor.wel = 0;
        nor.ops_left = -1;
        CHECK(kw_fs_mount(&fs, &chip.dev) == KW_OK);
        nor.ops_left = cut;
        r = kw_fs_write_file(&fs, "/cfg", vb, sizeof(vb));
        if (r == KW_OK && !nor.dead)
            finished = 1;                               /* ran to completion / 끝까지 실행했다 */
        else
            cuts++;

        nor.dead = 0;                                   /* power back on / 전원을 다시 켰다 */
        nor.wel = 0;
        nor.ops_left = -1;
        if (kw_fs_mount(&fs, &chip.dev) != KW_OK) {  /* must NOT need a format / 포맷이 필요하면 안 된다 */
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
              memcmp(got, "do not lose me", 14) == 0);  /* bystander intact / 무관한 파일은 온전하다 */
        CHECK(kw_fs_write_file(&fs, "/after", "ok", 2) == KW_OK);   /* still writable / 여전히 쓸 수 있다 */
        CHECK(kw_fs_read_file(&fs, "/after", got, 4) == 2);
        CHECK(kw_fs_unmount(&fs) == KW_OK);
    }
    CHECK(finished);
    CHECK(cuts >= 3 && saw_old >= 1 && saw_new >= 1);
    printf("(%d cut points: %d kept old, %d got new) ", cuts, saw_old, saw_new);
}

/* ---- 4. several threads on one file system -----------------------------
 * 4. 한 파일 시스템을 쓰는 여러 스레드 */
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
    CHECK(kw_ramdisk_init(&rd, mem, sizeof(mem), 1024, sizeof(mem) / 1024) == KW_OK);
    kw_sem_init(&fs_done, 0, 0);
    fs_bad = 0;
    CHECK(kw_fs_format(&shared_fs, &rd.dev) == KW_OK && kw_fs_mount(&shared_fs, &rd.dev) == KW_OK);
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

/* ---- 5. objects that are not open --------------------------------------
 * 5. 열리지 않은 객체 */
static uint8_t disk_a[64 * 1024], disk_b[32 * 1024];
static kw_ramdisk_t ram_a, ram_b;
static kw_fs_t fs_a, fs_b;

/* Two empty file systems, /ten with ten digits on the first one.
 * 빈 파일 시스템 두 개를 준비하고 첫 번째의 /ten에 숫자 열 자리를 넣는다. */
static void two_disks(void)
{
    memset(disk_a, 0xFF, sizeof(disk_a));
    memset(disk_b, 0xFF, sizeof(disk_b));
    CHECK(kw_ramdisk_init(&ram_a, disk_a, sizeof(disk_a), 512, sizeof(disk_a) / 512) == KW_OK);
    CHECK(kw_ramdisk_init(&ram_b, disk_b, sizeof(disk_b), 512, sizeof(disk_b) / 512) == KW_OK);
    CHECK(kw_fs_format(&fs_a, &ram_a.dev) == KW_OK && kw_fs_mount(&fs_a, &ram_a.dev) == KW_OK && kw_fs_format(&fs_b, &ram_b.dev) == KW_OK && kw_fs_mount(&fs_b, &ram_b.dev) == KW_OK);
    CHECK(kw_fs_write_file(&fs_a, "/ten", "0123456789", 10) == KW_OK);
}

/* Every call on a file that is not open is refused.
 * 열리지 않은 파일에 대한 모든 호출을 거부한다. */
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
    static kw_file_t f, g;                  /* zeroed: never opened / 0으로 초기화한 뒤 한 번도 열지 않았다 */
    static kw_dir_t d;
    static kw_fs_t never;                   /* never mounted: its mutex must not be touched
                                             * 마운트한 적이 없으므로 mutex를 건드리면 안 된다 */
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

    CHECK(kw_fs_open(&fs_a, &f, "/ten", 0) == KW_EINVAL);       /* no access mode: O_RDONLY of <fcntl.h>
                                                                 * 접근 모드 없음은 <fcntl.h>의 O_RDONLY다 */
    CHECK(kw_fs_open(&fs_a, &f, "/no", KW_FS_O_CREAT) == KW_EINVAL && kw_fs_stat(&fs_a, "/no", NULL) == KW_ENOENT);
    CHECK(kw_fs_open(&fs_a, &f, "/no", KW_FS_O_RDONLY) == KW_ENOENT);
    refused(&f);
    CHECK(kw_fs_open(&fs_a, &f, "/ten", KW_FS_O_RDONLY) == KW_OK && kw_fs_close(&f) == KW_OK);
    refused(&f);
    CHECK(kw_fs_opendir(&fs_a, &d, "/ten") == KW_EINVAL && kw_fs_closedir(&d) == KW_EINVAL);
    CHECK(kw_fs_opendir(&fs_a, &d, "/") == KW_OK && kw_fs_closedir(&d) == KW_OK);
    CHECK(kw_fs_readdir(&d, &e) == KW_EINVAL && kw_fs_closedir(&d) == KW_EINVAL);

    /* An object that is open stays the one it is.
     * 이미 열린 객체는 기존 상태를 유지한다. */
    CHECK(kw_fs_open(&fs_a, &g, "/ten", KW_FS_O_RDONLY) == KW_OK && kw_fs_open(&fs_a, &f, "/ten", KW_FS_O_RDONLY) == KW_OK);
    CHECK(kw_fs_read(&g, &c, 1) == 1 && kw_fs_open(&fs_a, &g, "/ten", KW_FS_O_RDONLY) == KW_EBUSY);
    CHECK(given_back(&fs_a));
    CHECK(kw_fs_read(&g, &c, 1) == 1 && c == '1');
    CHECK(kw_fs_opendir(&fs_a, &d, "/") == KW_OK && kw_fs_opendir(&fs_a, &d, "/") == KW_EBUSY);
    CHECK(given_back(&fs_a));
    CHECK(kw_fs_readdir(&d, &e) == 1);

    /* An unmount, and a mount without one, end what is open, on this file system only.
     * 마운트 해제뿐 아니라 해제 없이 다시 마운트해도 이 파일 시스템에 열려 있는 객체만 닫힌다. */
    CHECK(kw_fs_close(&f) == KW_OK && kw_fs_open(&fs_b, &f, "/b", KW_FS_O_RDWR | KW_FS_O_CREAT) == KW_OK);
    CHECK(kw_fs_unmount(&fs_a) == KW_OK && kw_fs_unmount(&fs_a) == KW_EINVAL);
    refused(&g);
    CHECK(kw_fs_readdir(&d, &e) == KW_EINVAL && kw_fs_closedir(&d) == KW_EINVAL);
    CHECK(kw_fs_write(&f, "b", 1) == 1 && kw_fs_sync(&f) == KW_OK);
    CHECK(kw_fs_mount(&fs_b, &ram_b.dev) == KW_OK);
    refused(&f);
    CHECK(kw_fs_read_file(&fs_b, "/b", &c, 1) == 1 && c == 'b');
    CHECK(kw_fs_unmount(&fs_b) == KW_OK);
}

/* ---- 6. the end of a file while another thread reads it -----------------
 * 6. 다른 스레드가 읽는 동안 파일 닫기 */
/* A device on which a read waits when somebody asks for it.
 * 요청하면 읽기 동작이 대기하는 장치다. */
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
    gate_after = kw_fs_read(&gate_file, back + 4000, 4000);     /* the closer has waited longer for the mutex
                                                                 * 닫는 쪽이 mutex를 더 오래 기다렸다 */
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
    CHECK(kw_fs_mount(&fs_a, &gate_dev) == KW_OK && kw_fs_write_file(&fs_a, "/big", big, 8000) == KW_OK);
    for (way = 0; way < 2; way++) {                             /* closed by kw_fs_close(), then by kw_fs_purge()
                                                                 * kw_fs_close()로 닫은 다음에는 kw_fs_purge()로 닫는다 */
        kw_sem_init(&fs_done, 0, 0);
        kw_sem_init(&gate_reached, 0, 0);
        kw_sem_init(&gate_open, 0, 0);
        gate_result = gate_after = gate_ended = 0;
        CHECK(kw_fs_open(&fs_a, &gate_file, "/big", KW_FS_O_RDONLY) == KW_OK);
        gate_armed = 1;
        CHECK(kw_thread_create(&gate_thr[0], "reader", gate_reader, NULL, gate_stk[0], sizeof(gate_stk[0]), 12,
                               KW_AFFINITY_ANY) == KW_OK);
        CHECK(kw_sem_take(&gate_reached, 20000) == KW_OK);      /* it is inside the device, with the mutex
                                                                 * mutex를 보유한 채 장치 안에 있다 */
        CHECK(kw_thread_create(&gate_thr[1], "closer", gate_closer, (void *)way, gate_stk[1], sizeof(gate_stk[1]), 11,
                               KW_AFFINITY_ANY) == KW_OK);
        CHECK(kw_thread_sleep(20) == KW_OK);
        CHECK(gate_ended == 0 && gate_result == 0);             /* the close waits for the read / 닫기는 읽기가 끝나길 기다린다 */
        CHECK(kw_sem_give(&gate_open) == KW_OK);
        CHECK(kw_sem_take(&fs_done, 20000) == KW_OK && kw_sem_take(&fs_done, 20000) == KW_OK);
        CHECK(kw_thread_join(&gate_thr[0], 2000) == KW_OK && kw_thread_join(&gate_thr[1], 2000) == KW_OK);
        CHECK(gate_result == 4000 && memcmp(back, big, 4000) == 0);
        CHECK(gate_ended == 1);
        /* The second read came before or behind the close, never into the middle of it.
         * 두 번째 읽기는 닫기 전이나 후에 일어나며 도중에는 절대 끼어들지 않는다. */
        CHECK(gate_after == KW_EINVAL || (gate_after == 4000 && memcmp(back, big, 8000) == 0));
        refused(&gate_file);
    }
    CHECK(kw_fs_unmount(&fs_a) == KW_OK && kw_fs_unmount(&fs_b) == KW_OK);
}

/* A call that waits for the mutex while another thread unmounts comes to a file system that is gone.
 * 다른 스레드가 마운트를 해제하는 동안 mutex를 기다리던 호출은 파일 시스템이 사라진 뒤에 접근하게 된다. */
static void gate_unmounter(void *arg)
{
    (void)arg;
    gate_ended = kw_fs_unmount(&fs_a) == KW_OK ? 1 : -1;
    kw_sem_give(&fs_done);
}

static kw_thread_t late_thr;
static uint32_t late_stk[2048];
static volatile int late_result;

static void late_caller(void *arg)
{
    kw_fs_dirent_t e;

    (void)arg;
    late_result = kw_fs_stat(&fs_a, "/big", &e);
    kw_sem_give(&fs_done);
}

/* Sleeps until `n` threads wait for the mutex of fs_a; 0 after 20 s.
 * `n`개 스레드가 fs_a의 mutex를 기다릴 때까지 잔다. 20 s가 지나면 0을 반환한다. */
static int waiting_for_fs_a(uint32_t n)
{
    int i;

    for (i = 0; i < 2000 && *(volatile uint32_t *)&fs_a.lock.nwait != n; i++)
        kw_thread_sleep(10);
    return i < 2000;
}

static void test_unmount_before_a_waiting_call(void)
{
    int i;

    two_disks();
    CHECK(kw_fs_unmount(&fs_a) == KW_OK);
    gate_dev = ram_a.dev;
    gate_dev.read = gate_read;
    CHECK(kw_fs_mount(&fs_a, &gate_dev) == KW_OK && kw_fs_write_file(&fs_a, "/big", big, 8000) == KW_OK);
    kw_sem_init(&fs_done, 0, 0);
    kw_sem_init(&gate_reached, 0, 0);
    kw_sem_init(&gate_open, 0, 0);
    gate_result = gate_after = gate_ended = 0;
    late_result = 1;
    CHECK(kw_fs_open(&fs_a, &gate_file, "/big", KW_FS_O_RDONLY) == KW_OK);
    gate_armed = 1;
    CHECK(kw_thread_create(&gate_thr[0], "reader", gate_reader, NULL, gate_stk[0], sizeof(gate_stk[0]), 12,
                           KW_AFFINITY_ANY) == KW_OK);
    CHECK(kw_sem_take(&gate_reached, 20000) == KW_OK);          /* it is inside the device, with the mutex
                                                                 * mutex를 보유한 채 장치 안에 있다 */
    /* The unmount is the more urgent of the two that wait: it gets the mutex first.
     * 대기 중인 두 작업 중 마운트 해제의 우선순위가 높아 mutex를 먼저 얻는다. */
    CHECK(kw_thread_create(&late_thr, "late", late_caller, NULL, late_stk, sizeof(late_stk), 13, KW_AFFINITY_ANY) == KW_OK);
    CHECK(waiting_for_fs_a(1));
    CHECK(kw_thread_create(&gate_thr[1], "unmounter", gate_unmounter, NULL, gate_stk[1], sizeof(gate_stk[1]), 11,
                           KW_AFFINITY_ANY) == KW_OK);
    CHECK(waiting_for_fs_a(2));
    CHECK(gate_ended == 0 && late_result == 1);
    CHECK(kw_sem_give(&gate_open) == KW_OK);
    for (i = 0; i < 3; i++)
        CHECK(kw_sem_take(&fs_done, 20000) == KW_OK);
    CHECK(kw_thread_join(&gate_thr[0], 2000) == KW_OK && kw_thread_join(&gate_thr[1], 2000) == KW_OK &&
          kw_thread_join(&late_thr, 2000) == KW_OK);
    CHECK(gate_result == 4000 && gate_ended == 1);
    CHECK(late_result == KW_EINVAL);
    CHECK(gate_after == KW_EINVAL);
    CHECK(given_back(&fs_a));
    refused(&gate_file);
    CHECK(kw_fs_unmount(&fs_b) == KW_OK);
}

/* ---- 7. two threads on one file ----------------------------------------
 * 7. 한 파일을 쓰는 두 스레드 */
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

    /* One position for both: every record is there, whole, in the order of its writer.
     * 파일 위치를 공유한다. 모든 기록이 온전하고 각 작성자가 쓴 순서대로 남는다. */
    CHECK(kw_fs_seek(&pair_file, 0, KW_FS_SEEK_SET) == 0);
    for (i = 0; i < 2 * PAIR_RECORDS && kw_fs_read(&pair_file, rec, sizeof(rec)) == (int)sizeof(rec); i++)
        order += rec[0] < 2 && rec[1] == next[rec[0]]++ && rec[2] == ~rec[1];
    CHECK(order == 2 * PAIR_RECORDS);

    /* And every record goes to one of two readers.
     * 모든 기록은 읽는 두 스레드 중 한쪽에만 전달된다. */
    CHECK(kw_fs_seek(&pair_file, 0, KW_FS_SEEK_SET) == 0);
    memset(pair_seen, 0, sizeof(pair_seen));
    pair_run(pair_reader);
    for (i = 0; i < 2 * PAIR_RECORDS; i++)
        once += pair_seen[i / PAIR_RECORDS][i % PAIR_RECORDS] == 1;
    CHECK(pair_bad == 0 && once == 2 * PAIR_RECORDS);
    CHECK(kw_fs_close(&pair_file) == KW_OK);
    CHECK(kw_fs_unmount(&fs_a) == KW_OK && kw_fs_unmount(&fs_b) == KW_OK);
}

/* ---- 8. purge ----------------------------------------------------------
 * 8. 일괄 정리 */
/* The memory of a module, with objects of its own, and the neighbours behind and in front of it.
 * 자체 객체를 가진 모듈의 메모리와 그 앞뒤의 이웃 영역. */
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

    CHECK(kw_fs_purge(0, UINTPTR_MAX) == 0);                    /* nothing is mounted / 마운트된 것이 없다 */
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
    CHECK(kw_fs_stat(&fs_a, "/new", &e) == KW_OK && e.size == 0);           /* not committed yet / 아직 커밋하지 않았다 */

    CHECK(kw_fs_purge(MODULE_HI, MODULE_LO) == 0 && kw_fs_purge(MODULE_LO, MODULE_LO) == 0);
    CHECK(kw_fs_purge(MODULE_LO, MODULE_HI) == 4);              /* two files and two directories, the closed file not
                                                                 * 파일 두 개와 디렉터리 두 개다. 이미 닫은 파일은 제외한다 */
    CHECK(kw_fs_purge(MODULE_LO, MODULE_HI) == 0);
    refused(&m->f[0]);
    CHECK(kw_fs_readdir(&m->d[1], &e) == KW_EINVAL);

    /* The heap gives the memory to somebody else, and nobody follows a list into it.
     * 힙이 메모리를 다른 쪽에 넘긴 뒤에는 아무도 목록을 따라 그 메모리에 접근하지 않는다. */
    memset(m, 0x5A, sizeof(*m));
    CHECK(kw_fs_mkdir(&fs_a, "/dir") == KW_OK && kw_fs_mkdir(&fs_b, "/dir") == KW_OK);
    CHECK(kw_fs_read_file(&fs_a, "/new", buf, sizeof(buf)) == 6 && memcmp(buf, "from a", 6) == 0);
    CHECK(kw_fs_read_file(&fs_b, "/new", buf, sizeof(buf)) == 6 && memcmp(buf, "from b", 6) == 0);

    /* The neighbours have kept their files and positions.
     * 이웃 영역의 파일과 위치는 그대로다. */
    CHECK(kw_fs_read(&mem.before, buf, sizeof(buf)) == 6 && memcmp(buf, "456789", 6) == 0);
    CHECK(kw_fs_write(&mem.behind, "book", 4) == 4 && kw_fs_close(&mem.behind) == KW_OK && kw_fs_close(&mem.before) == KW_OK);
    CHECK(kw_fs_read_file(&fs_a, "/log", buf, sizeof(buf)) == 7 && memcmp(buf, "logbook", 7) == 0);
    CHECK(kw_fs_unmount(&fs_a) == KW_OK && kw_fs_unmount(&fs_b) == KW_OK);
}

/* ---- 9. power loss with open files, up to the end of a purge -------------
 * 9. 열린 파일이 있는 상태에서 일괄 정리 끝까지의 전원 차단 */
/* A module replaces /cfg and appends to /log, commits a part of the log, and is unloaded. The power fails at every
 * possible flash operation of that.
 * 모듈이 /cfg를 교체하고 /log에 이어 쓴 뒤 로그 일부를 커밋하고 언로드된다. 이 과정의 모든 플래시 작업에서 전원을 끊어 본다. */
static void test_purge_power_loss(void)
{
    static uint8_t baseline[NOR_SIZE], vb[300], got[400];
    static kw_fs_t fs;
    struct module_block *m = &mem.module;
    long cut;
    int cuts = 0, finished = 0, saw_old = 0, saw_new = 0, saw_part = 0, saw_all = 0;

    memset(vb, 'B', sizeof(vb));
    norsim_reset(&nor);
    chip_setup();
    CHECK(kw_spinor_init(&chip, 0) == KW_OK && kw_fs_format(&fs, &chip.dev) == KW_OK && kw_fs_mount(&fs, &chip.dev) == KW_OK);
    CHECK(kw_fs_write_file(&fs, "/cfg", "old", 3) == KW_OK && kw_fs_write_file(&fs, "/log", "one,", 4) == KW_OK);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
    memcpy(baseline, nor.mem, NOR_SIZE);

    for (cut = 0; cut < 400 && !finished; cut++) {
        int synced, n;

        memcpy(nor.mem, baseline, NOR_SIZE);
        CHECK(kw_fs_mount(&fs, &chip.dev) == KW_OK);
        memset(&mem, 0, sizeof(mem));
        CHECK(kw_fs_open(&fs, &m->f[0], "/cfg", KW_FS_O_WRONLY | KW_FS_O_TRUNC) == KW_OK);
        CHECK(kw_fs_open(&fs, &m->f[1], "/log", KW_FS_O_WRONLY | KW_FS_O_APPEND) == KW_OK);
        CHECK(kw_fs_opendir(&fs, &m->d[0], "/") == KW_OK);
        nor.ops_left = cut;
        (void)kw_fs_write(&m->f[0], vb, sizeof(vb));
        (void)kw_fs_write(&m->f[1], "two,", 4);
        synced = kw_fs_sync(&m->f[1]) == KW_OK && !nor.dead;
        (void)kw_fs_write(&m->f[1], "three", 5);
        CHECK(kw_fs_purge(MODULE_LO, MODULE_HI) == 3);          /* also when the device is dead / 장치가 멈춘 경우에도 같다 */
        CHECK(kw_fs_close(&m->f[0]) == KW_EINVAL && kw_fs_closedir(&m->d[0]) == KW_EINVAL);
        finished = !nor.dead;
        cuts += nor.dead;

        nor.dead = 0;                                           /* power back on / 전원을 다시 켰다 */
        nor.wel = 0;
        nor.ops_left = -1;
        memset(m, 0x5A, sizeof(*m));
        if (kw_fs_mount(&fs, &chip.dev) != KW_OK) {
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
        CHECK(!synced || n >= 8);                               /* what was committed stays / 커밋한 내용은 남는다 */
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
    KW_TEST_NAMED("test_fs_mount_writes_nothing", test_mount_writes_nothing)
    KW_TEST_NAMED("test_fs_ramdisk_range", test_ramdisk_range)
    KW_TEST_NAMED("test_fs_write_too_long", test_write_too_long)
    KW_TEST_NAMED("test_fs_put_size", test_put_size)
    KW_TEST_NAMED("test_fs_df_of_much", test_df_of_much)
    KW_TEST_NAMED("test_fs_spinor", test_spinor)
    KW_TEST_NAMED("test_fs_power_loss", test_power_loss)
    KW_TEST_NAMED("test_fs_threads", test_fs_threads)
    KW_TEST_NAMED("test_fs_not_open", test_not_open)
    KW_TEST_NAMED("test_fs_close_during_read", test_close_during_read)
    KW_TEST_NAMED("test_fs_unmount_before_a_waiting_call", test_unmount_before_a_waiting_call)
    KW_TEST_NAMED("test_fs_shared_file", test_shared_file)
    KW_TEST_NAMED("test_fs_purge", test_purge)
    KW_TEST_NAMED("test_fs_purge_power_loss", test_purge_power_loss)
KW_TESTS_END
