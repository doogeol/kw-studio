/* The guards between littlefs and its block device (kw/guard.h, kw_sweep.h): a file system that is damaged, on the medium or in
 * memory, must not reach a driver with a block that the device does not have. The device is a RAM disk between two fields of a
 * pattern, behind functions that count who comes in.
 * littlefs와 블록 장치 사이의 보호 검사다(kw/guard.h, kw_sweep.h). 매체나 메모리에서 파일 시스템이 손상돼도 장치에 없는
 * 블록으로 드라이버를 호출하면 안 된다. 장치는 양쪽에 패턴 영역을 둔 RAM 디스크로, 접근하는 주체를 세는 함수를 거쳐 사용한다. */
#include "kw_test.h"
#include <kw/guard.h>
#include <kw/kw_fs.h>
#include "kw_sweep.h"

KW_SWEEP_MAIN

#define FIELD  8192u
#define BS     512u
#define SMALL  32u                          /* blocks of the device / 실제 장치의 블록 수 */
#define LARGE  64u                          /* and of the one that a file system on it was made for
                                             * 파일 시스템을 만들 때 기준으로 삼은 장치의 블록 수 */
#define UNIT   16u
static uint8_t arena[FIELD + LARGE * BS + FIELD], should[sizeof arena], buf[sizeof arena];
static uint32_t entered;
static struct kw_sweep_medium medium = { arena, should, sizeof arena, &entered, 0, 0 };
static kw_ramdisk_t rd;
static kw_blockdev_t dev;                   /* what the file system gets / 파일 시스템에 전달되는 값 */
static kw_fs_t fs;

static int dev_read(void *ctx, uint32_t block, uint32_t off, void *to, uint32_t size)
{
    entered++;
    return rd.dev.read(ctx, block, off, to, size);
}
static int dev_prog(void *ctx, uint32_t block, uint32_t off, const void *from, uint32_t size)
{
    entered++;
    return rd.dev.prog(ctx, block, off, from, size);
}
static int dev_erase(void *ctx, uint32_t block)
{
    entered++;
    return rd.dev.erase(ctx, block);
}

/* The device with this many blocks, over the same memory.
 * 같은 메모리에 이 개수의 블록을 둔 장치다. */
static void device(uint32_t blocks)
{
    CHECK(kw_ramdisk_init(&rd, arena + FIELD, blocks * BS, BS, blocks) == KW_OK);
    dev = rd.dev;
    dev.read = dev_read;
    dev.prog = dev_prog;
    dev.erase = dev_erase;
    dev.read_size = dev.prog_size = UNIT;
}

/* Nothing outside the first `blocks` blocks of the arena has changed since kw_sweep_begin().
 * kw_sweep_begin() 이후 메모리 영역의 첫 `blocks`개 블록 밖은 바뀌지 않았다. */
static int fields_hold(uint32_t blocks)
{
    memcpy(should + FIELD, arena + FIELD, blocks * BS);
    return kw_sweep_accepted(&medium, "file system", blocks, 0, 0, 1);
}

static struct kw_guard_trip trip(void)
{
    struct kw_guard_trip t;

    kw_guard_get(&t);
    return t;
}

/* What littlefs may never ask for, asked in its place.
 * littlefs가 절대 요청하면 안 되는 작업을 대신 요청한다. */
static void test_requests(void)
{
    static struct kw_sweep_set blocks, offs;
    uint32_t i, j, k, bad = 0, refused = 0;

    memset(arena, 0xA5, sizeof arena);
    device(SMALL);
    CHECK(kw_fs_format(&fs, &dev) == KW_OK && kw_fs_mount(&fs, &dev) == KW_OK && kw_fs_bad_requests(&fs) == 0u);
    kw_sweep_begin(&medium);
    kw_sweep_edges(&blocks, SMALL, 1);
    kw_sweep_wraps(&blocks, BS);
    kw_sweep_edges(&offs, BS, UNIT);
    kw_sweep_wraps(&offs, BS);
    for (i = 0; i < blocks.n; i++) {
        int good = blocks.v[i] < SMALL;

        if (!good && KW_SWEEP_MUTANT == 2 && blocks.v[i] * BS > LARGE * BS)
            continue;                                       /* it would leave the arena and end the program
                                                             * 할당 영역을 벗어나 프로그램이 종료될 것이다. */
        if (!good) {
            refused++;
            bad += fs.cfg.erase(&fs.cfg, blocks.v[i]) != LFS_ERR_INVAL;
            bad += !kw_sweep_refused(&medium, "fs erase", blocks.v[i], 0, 0, 1);
        }
        for (j = 0; j < offs.n; j++)
            for (k = 0; k < offs.n; k++) {
                const uint32_t b = blocks.v[i], o = offs.v[j], n = offs.v[k];
                int fine = good && kw_sweep_in(o, n, BS) && o % UNIT == 0u && n % UNIT == 0u;

                if (fine) {
                    bad += fs.cfg.read(&fs.cfg, b, o, buf, n) != 0;
                    kw_sweep_begin(&medium);
                    continue;
                }
                if (KW_SWEEP_MUTANT == 2 && (o > 2u * BS || n > 2u * BS))
                    continue;
                refused += 2u;
                bad += fs.cfg.read(&fs.cfg, b, o, buf, n) != LFS_ERR_INVAL;
                bad += !kw_sweep_refused(&medium, "fs read", b, o, n, 0);
                bad += fs.cfg.prog(&fs.cfg, b, o, buf, n) != LFS_ERR_INVAL;
                if (good && kw_sweep_in(o, n, BS)) {        /* a layer is missing, and what lies below knows no units
                                                             * 계층 하나가 빠져 있고 아래쪽은 단위 정보를 모른다 */
                    bad += entered != medium.seen;
                    kw_sweep_begin(&medium);
                } else {
                    bad += !kw_sweep_refused(&medium, "fs prog", b, o, n, 1);
                }
            }
    }
    CHECK(bad == 0u && refused > 1000u && kw_fs_bad_requests(&fs) == refused && kw_guard_seen[KW_GUARD_FS_L3] == refused);
    CHECK(trip().trips == 0u && kw_guard_seen[KW_GUARD_RAMDISK_L2] == 0u);
    fs.bad_requests = 0;
}

/* A device with more units than a driver can count: 2^27 blocks of 32 units. One with 4 GiB is none of these.
 * 장치의 단위 수가 드라이버가 셀 수 있는 범위를 넘는다. 32단위짜리 블록이 2^27개다. 4 GiB 장치는 여기에 해당하지 않는다. */
static void test_geometry(void)
{
    kw_blockdev_t odd = dev;
    uint32_t before = entered;

    odd.block_count = 1u << 27;
    CHECK(kw_fs_mount(&fs, &odd) == KW_EINVAL && kw_fs_format(&fs, &odd) == KW_EINVAL);
    odd.block_count = (1u << 27) + SMALL;                   /* modulo 2^32 it has the right size
                                                             * 2^32로 나눈 나머지만 보면 크기가 맞는다 */
    CHECK(kw_fs_mount(&fs, &odd) == KW_EINVAL && entered == before);
    odd.block_count = 1u << 23;
    CHECK(kw_fs_mount(&fs, &odd) == KW_EIO && entered != before);
}

/* A file system that was made for twice the blocks that are there: a smaller chip, a partition that has shrunk.
 * 실제보다 두 배 많은 블록에 맞춰 만든 파일 시스템이다. 칩이 더 작거나 파티션이 줄어든 경우다. */
static void test_superblock(void)
{
    static uint8_t some[6000];
    uint32_t total = 0, i;
    kw_file_t f;
    int r;

    memset(arena, 0xFF, sizeof arena);
    device(LARGE);
    CHECK(kw_fs_format(&fs, &dev) == KW_OK && kw_fs_mount(&fs, &dev) == KW_OK);
    for (i = 0; i < sizeof some; i++)
        some[i] = (uint8_t)(i * 13u);
    CHECK(kw_fs_write_file(&fs, "/a", some, sizeof some) == KW_OK && kw_fs_write_file(&fs, "/b", some, sizeof some) == KW_OK);
    CHECK(kw_fs_write_file(&fs, "/c", some, sizeof some) == KW_OK && kw_fs_unmount(&fs) == KW_OK);
    kw_sweep_begin(&medium);
    device(SMALL);
    r = kw_fs_mount(&fs, &dev);
    CHECK(r == KW_EIO && kw_fs_usage(&fs, NULL, &total) == KW_EINVAL && kw_fs_bad_requests(&fs) == 0u);
    CHECK(memcmp(arena, should, sizeof arena) == 0);        /* it was looked at and left alone / 확인만 하고 그대로 뒀다 */
    if (r == KW_OK) {                                       /* a layer is missing: it is in use now
                                                             * 계층 하나가 빠져 이제 사용 중이다 */
        for (i = 0; i < 40u; i++) {
            char name[8];

            snprintf(name, sizeof name, "/n%u", i);
            (void)kw_fs_write_file(&fs, name, some, 700);
            (void)kw_fs_read_file(&fs, i % 3u == 0u ? "/a" : i % 3u == 1u ? "/b" : "/c", buf, sizeof some);
            if (i % 4u == 3u)
                (void)kw_fs_remove(&fs, name);
        }
        CHECK(kw_fs_open(&fs, &f, "/a", KW_FS_O_RDWR | KW_FS_O_APPEND) != KW_OK || kw_fs_write(&f, some, 2000) < 0 ||
              kw_fs_close(&f) < 0);
        printf("(%u requests outside the device) ", kw_fs_bad_requests(&fs));
        CHECK(kw_fs_bad_requests(&fs) != 0u || (KW_GUARD_MUT) != KW_GUARD_BIT(FS_L1));
        (void)fields_hold(SMALL);
    }
    CHECK(kw_fs_format(&fs, &dev) == KW_OK && kw_fs_mount(&fs, &dev) == KW_OK && kw_fs_usage(&fs, NULL, &total) == KW_OK && total == SMALL);
}

/* A pointer in the memory of an open file is damaged: littlefs programs whatever block it names.
 * 열린 파일의 메모리에서 포인터가 손상됐다. littlefs는 그 포인터가 가리키는 블록이 무엇이든 프로그램한다. */
static void test_file_pointer(void)
{
    static const uint32_t wrong[] = { SMALL, SMALL + 1u, LARGE - 1u, (1u << 23) + 9u, 0x7FFFFFFFu };
    kw_file_t f;
    char got[4];
    uint32_t i;

    memset(buf, 'x', 300);
    for (i = 0; i < (KW_SWEEP_MUTANT == 2 ? 3u : sizeof wrong / sizeof wrong[0]); i++) {     /* the others would end the program
         * 나머지는 프로그램을 종료시킬 수 있다 */
        kw_sweep_begin(&medium);
        CHECK(kw_fs_write_file(&fs, "/keep", "kept", 4) == KW_OK);
        CHECK(kw_fs_open(&fs, &f, "/f", KW_FS_O_WRONLY | KW_FS_O_CREAT | KW_FS_O_TRUNC) == KW_OK);
        CHECK(kw_fs_write(&f, buf, 300) == 300);            /* more than stays inline: its block is allocated
                                                             * 인라인 한도를 넘어 별도 블록이 할당된다 */
        f.f.block = f.f.cache.block = wrong[i];
        CHECK(kw_fs_write(&f, buf, 100) == KW_EINVAL && kw_fs_bad_requests(&fs) == 1u);
        (void)kw_fs_close(&f);
        CHECK(fields_hold(SMALL) && trip().trips == 0u);
        CHECK(kw_fs_unmount(&fs) == KW_OK && kw_fs_mount(&fs, &dev) == KW_OK && kw_fs_bad_requests(&fs) == 0u);
        CHECK(kw_fs_read_file(&fs, "/keep", got, 4) == 4 && memcmp(got, "kept", 4) == 0);
    }
    CHECK(kw_fs_unmount(&fs) == KW_OK && kw_fs_bad_requests(&fs) == 0u);
}

/* A read whose destination is the running firmware. A small piece comes from the cache of littlefs: no driver would see it.
 * 읽기 대상 버퍼가 실행 중인 펌웨어인 경우다. 작은 조각은 littlefs 캐시에서 오므로 어떤 드라이버도 이 요청을 보지 못한다. */
static void test_dest(void)
{
    static const uint32_t sizes[] = { 1, 16, 64, 256, 1024 };
    kw_file_t f;
    uint32_t i, k;

    memset(buf, 0x11, 2000);
    CHECK(kw_fs_mount(&fs, &dev) == KW_OK && kw_fs_write_file(&fs, "/a", buf, 2000) == KW_OK && kw_fs_write_file(&fs, "/s", buf, 40) == KW_OK);
    memset(buf, 0x5A, 4096);
    kw_guard_code[0] = (uintptr_t)buf + 1024u;
    kw_guard_code[1] = (uintptr_t)buf + 2048u;
    CHECK(kw_fs_open(&fs, &f, "/a", KW_FS_O_RDONLY) == KW_OK);
    for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++)
        CHECK(kw_fs_read(&f, buf + 1024, sizes[i]) == KW_EINVAL && kw_fs_read(&f, buf + 1025u - sizes[i], sizes[i]) == KW_EINVAL);
    if (((KW_GUARD_MUT) & KW_GUARD_BIT(MEM_M1)) == 0u)      /* else nobody stops it / 그렇지 않으면 아무도 막지 못한다 */
        CHECK(kw_fs_read(&f, NULL, 4) == KW_EINVAL);
    CHECK(kw_fs_read_file(&fs, "/s", buf + 2047, 40) == KW_EINVAL);
    CHECK(kw_fs_read(&f, buf + 1024, 0) == 0 && kw_fs_read(&f, buf + 1008, 16) == 16 && kw_fs_read(&f, buf + 2048, 16) == 16);
    CHECK(buf[1008] == 0x11 && buf[2063] == 0x11 && kw_fs_close(&f) == KW_OK);
    for (i = 1024, k = 0; i < 2048u; i++)
        k += buf[i] != 0x5Au;
    CHECK(k == 0u);
    kw_sweep_harm += k != 0u;
    kw_guard_code[0] = kw_guard_code[1] = 0;
    CHECK(kw_fs_unmount(&fs) == KW_OK);
    kw_sweep_verdict();
}

KW_TESTS_BEGIN
    KW_TEST(test_requests)
    KW_TEST(test_geometry)
    KW_TEST(test_superblock)
    KW_TEST(test_file_pointer)
    KW_TEST(test_dest)
KW_TESTS_END
