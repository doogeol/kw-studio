/* A file system on an eMMC partition, through the partition layer.
 * 파티션 계층을 통해 eMMC 파티션에 만든 파일 시스템 */
#include <kw/kw_fs.h>
#include <kw/storage.h>
#include "mmc_fixture.h"

static kw_fs_t fs;
static struct kw_part_blockdev pb;

static void open_partition(void)
{
    CHECK(mmc_start('A') == KW_DEV_READY);
    CHECK(kw_blockdev_from_partition(&kw_partitions[KW_PART_FS], &pb, 0) == KW_OK && pb.bd.read_size == 512u &&
          pb.bd.prog_size == 512u && pb.bd.block_size == 4096u && pb.bd.block_count == 64u);
}

#if KW_CFG_FS_CACHE == 512
static int holds(const char *path, uint32_t blocks, uint32_t seed)
{
    memset(mmc_back, 0, sizeof mmc_back);
    return kw_fs_read_file(&fs, path, mmc_back, sizeof mmc_back) == (int)(blocks * 512u) && mmc_same(mmc_back, blocks, seed);
}

static void test_files(void)
{
    uint32_t i;

    open_partition();
    CHECK(kw_fs_format(&fs, &pb.bd) == KW_OK && kw_fs_mount(&fs, &pb.bd) == KW_OK);
    for (i = 0; i < 6u; i++) {
        mmc_fill(mmc_buf, 9, i);
        CHECK(kw_fs_write_file(&fs, i & 1u ? "/odd" : "/even", mmc_buf, 9u * 512u) == KW_OK);
    }
    CHECK(kw_fs_unmount(&fs) == KW_OK && kw_pm_suspend() == KW_OK && kw_pm_resume() == 0);
    CHECK(kw_fs_mount(&fs, &pb.bd) == KW_OK && holds("/odd", 9, 5) && holds("/even", 9, 4));
    CHECK(kw_fs_unmount(&fs) == KW_OK && kw_part_sync(&kw_partitions[KW_PART_FS]) == KW_OK && mmc_sound());
}

/* A file is replaced and the power goes at the n-th block that the device programs, for every n: the file has the old or the new
 * contents, and the new ones if the write had returned KW_OK.
 * 파일을 교체할 때 장치가 프로그램하는 n번째 블록에서 전원을 끊는다. 모든 n에 대해 파일에는 이전 또는 새 내용이 있어야 하며
 * 쓰기가 KW_OK를 반환했다면 새 내용이어야 한다. */
static void test_power_cut(void)
{
    const int32_t far = 100000;
    uint32_t total, n, old = 0, new = 0, bad = 0;

    open_partition();
#if KW_CFG_EMMC_CACHE
    mmc_power_on('A');
    mmc_card.cfg.has_cache = 1;
    mmc_card.ext_csd[250] = 1;
    CHECK(mmc_probe() == 0 && (H->card.flags & KW_EMMC_F_CACHE));
#endif
    mmc_fill(mmc_buf, 5, 1);
    CHECK(kw_fs_format(&fs, &pb.bd) == KW_OK && kw_fs_mount(&fs, &pb.bd) == KW_OK && kw_fs_write_file(&fs, "/cfg", mmc_buf, 2560) == KW_OK);
    mmc_card.fault.power_cut_block = far;
    CHECK(kw_fs_write_file(&fs, "/cfg", mmc_buf, 2560) == KW_OK);
    total = (uint32_t)(far - mmc_card.fault.power_cut_block);
    CHECK(total >= 6u);
    for (n = 0; n < total; n++) {
        uint32_t seed = 2u + n;
        int r;

        mmc_card.fault.power_cut_block = -1;
        mmc_fill(mmc_buf, 5, 1);
        bad += kw_fs_write_file(&fs, "/cfg", mmc_buf, 2560) != KW_OK || !holds("/cfg", 5, 1);
        mmc_card.fault.power_cut_block = (int32_t)n;
        mmc_fill(mmc_buf, 5, seed);
        r = kw_fs_write_file(&fs, "/cfg", mmc_buf, 2560);
        mmc_card.fault.power_cut_block = -1;
        mmc_power_cycle();
        bad += kw_emmc_restart(HOST) != KW_OK || kw_fs_mount(&fs, &pb.bd) != KW_OK;
        (void)kw_emmc_sync(HOST);                               /* tells of what went with the power
                                                                 * 전원 차단으로 사라진 내용을 알린다. */
        if (holds("/cfg", 5, seed))
            new++;
        else if (r != KW_OK && holds("/cfg", 5, 1))
            old++;
        else
            bad++;
    }
    CHECK(bad == 0u && old != 0u && mmc_clean());
    (void)new;
    CHECK(kw_fs_unmount(&fs) == KW_OK);
}
#else
/* A cache that is no multiple of the block: refused, because a smaller write would have to read the block again.
 * 캐시 크기가 블록 크기의 배수가 아니면 작은 쓰기 때 블록을 다시 읽어야 하므로 거부한다. */
static void test_small_cache(void)
{
    open_partition();
    CHECK(kw_fs_mount(&fs, &pb.bd) == KW_EINVAL && kw_fs_format(&fs, &pb.bd) == KW_EINVAL && mmc_card.nlog == 0u);
}
#endif

MMC_SUITE_BEGIN(emmc_fs)
#if KW_CFG_FS_CACHE == 512
    KW_TEST(test_files)
    KW_TEST(test_power_cut)
#else
    KW_TEST(test_small_cache)
#endif
MMC_SUITE_END(emmc_fs)
