/* Host test of the partition layer on class mmc: which call of the eMMC subsystem is reached with which arguments. The
 * subsystem is replaced by the functions below, so neither a card nor a controller takes part.
 * mmc 클래스 파티션 계층의 호스트 테스트다. 어떤 인수로 eMMC 서브시스템의 어느 함수를 호출하는지 확인한다. 서브시스템을 아래
 * 함수로 대체하므로 카드와 컨트롤러 모두 사용하지 않는다. */
#include <stddef.h>
#include <string.h>
#include <kw/emmc.h>
#include <kw/guard.h>
#include <kw/storage.h>
#include <devicetree_generated.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "sync_test.h"
#include "tblk.h"

#define USER_BLOCKS 0x4800u                     /* the partition "user" ends here / "user" 파티션은 여기서 끝난다 */
#define BOOT_BLOCKS 0x400u                      /* ... and fw-a and fw-b here / fw-a와 fw-b는 여기서 끝난다 */

static struct { char what; const struct kw_device *dev; uint32_t area, block, count; const void *buf; } last;
static uint32_t calls, quiesced;
static int result, quiesce_result[2];
static uint32_t sec_count = USER_BLOCKS, boot_blocks = BOOT_BLOCKS;

static int note(char what, const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count)
{
    last.what = what;
    last.dev = dev;
    last.area = area;
    last.block = block;
    last.buf = buf;
    last.count = count;
    calls++;
    return result;
}
int kw_emmc_read(const struct kw_device *dev, uint32_t area, uint32_t block, void *buf, uint32_t count)
{
    return note('r', dev, area, block, buf, count);
}
int kw_emmc_write(const struct kw_device *dev, uint32_t area, uint32_t block, const void *buf, uint32_t count)
{
    return note('w', dev, area, block, buf, count);
}
int kw_emmc_sync(const struct kw_device *dev) { return note('s', dev, 0, 0, NULL, 0); }
int kw_emmc_get_info(const struct kw_device *dev, struct kw_emmc_info *info)
{
    memset(info, 0xA5, sizeof *info);
    info->sec_count = sec_count;
    info->boot_blocks = boot_blocks;
    return note('i', dev, 0, 0, NULL, 0);
}
int kw_emmc_quiesce(const struct kw_device *dev)
{
    quiesced |= dev == &kw_dev_host0 ? 1u : dev == &kw_dev_host1 ? 2u : 4u;
    return quiesce_result[dev == &kw_dev_host1];
}

#define LAST(w, a, b, n) (last.what == (w) && last.dev == &kw_dev_host0 && last.area == (a) && last.block == (b) && last.count == (n))
static uint8_t buf[1024];
static const struct kw_partition *user = &kw_partitions[KW_PART_USER], *bl1 = &kw_partitions[KW_PART_BL1_A],
                                 *fw_a = &kw_partitions[KW_PART_FW_A], *fw_b = &kw_partitions[KW_PART_FW_B];

static void test_calls(void)
{
    CHECK(kw_storage_attach() == KW_OK);
    CHECK(kw_part_read(user, 3, buf, 2) == KW_OK && LAST('r', KW_EMMC_AREA_USER, 0x803u, 2) && last.buf == buf);
    CHECK(kw_part_write(user, 0x3FFF, buf, 1) == KW_OK && LAST('w', KW_EMMC_AREA_USER, 0x47FFu, 1) && last.buf == buf);
    CHECK(kw_part_read(bl1, 0, buf, 1) == KW_OK && LAST('r', KW_EMMC_AREA_BOOT1, 0u, 1));
    CHECK(kw_part_write(fw_a, 1, buf, 1) == KW_OK && LAST('w', KW_EMMC_AREA_BOOT1, 0x81u, 1));
    CHECK(kw_part_read(fw_b, 2, buf, 2) == KW_OK && LAST('r', KW_EMMC_AREA_BOOT2, 0x82u, 2));
    CHECK(kw_part_sync(fw_b) == KW_OK && LAST('s', 0, 0, 0));
    calls = 0;
    CHECK(kw_part_write(bl1, 0, buf, 1) == KW_EPERM && kw_part_erase(bl1, 0, 1) == KW_EPERM);
    CHECK(kw_part_read(user, 0x4000, buf, 1) == KW_EINVAL && kw_part_write(user, 0xFFFFFFF0u, buf, 0x20) == KW_EINVAL);
    CHECK(kw_part_erase(user, 0x4000, 1) == KW_EINVAL && kw_part_erase(user, 0, 0x4000) == KW_OK);     /* nothing to erase
         * 지울 것이 없다 */
    CHECK(calls == 0);
    result = KW_EIO;                                        /* handed through / 그대로 전달한다 */
    CHECK(kw_part_read(user, 0, buf, 1) == KW_EIO && kw_part_write(user, 0, buf, 1) == KW_EIO && kw_part_sync(user) == KW_EIO);
    result = KW_OK;
}

static void test_geometry(void)
{
    struct kw_storage_geometry g;
    struct kw_part_blockdev pb;

    CHECK(kw_part_geometry(user, &g) == KW_OK && g.unit == 512 && g.count == 0x4000 && g.erase_units == 0 && g.flags == 0);
    CHECK(kw_part_geometry(bl1, &g) == KW_OK && g.count == 0x80 && g.flags == KW_STORAGE_F_READ_ONLY);
    CHECK(kw_blockdev_from_partition(user, &pb, 0) == KW_OK && pb.bd.block_size == 4096 && pb.bd.block_count == 0x800);
    CHECK(pb.bd.read_size == 512 && pb.bd.prog_size == 512);
    CHECK(pb.bd.read(pb.bd.ctx, 5, 1024, buf, 1024) == KW_OK && LAST('r', KW_EMMC_AREA_USER, 0x82Au, 2));
    CHECK(pb.bd.prog(pb.bd.ctx, 0x7FF, 3584, buf, 512) == KW_OK && LAST('w', KW_EMMC_AREA_USER, 0x47FFu, 1));
    calls = 0;
    CHECK(pb.bd.erase(pb.bd.ctx, 1) == KW_OK && calls == 0 && pb.bd.sync(pb.bd.ctx) == KW_OK && last.what == 's');
    /* The size of the area that holds the partition counts, not that of another one.
     * 파티션이 속한 영역의 크기만 기준으로 삼는다. */
    boot_blocks = BOOT_BLOCKS - 1;
    CHECK(kw_storage_attach() == KW_EINVAL && kw_part_read(fw_a, 0, buf, 1) == KW_EINVAL && kw_part_read(fw_b, 0, buf, 1) == KW_EINVAL);
    CHECK(kw_part_read(bl1, 0, buf, 1) == KW_OK && kw_part_read(user, 0, buf, 1) == KW_OK);
    CHECK(kw_blockdev_from_partition(fw_a, &pb, 0) == KW_EINVAL && kw_blockdev_from_partition(bl1, &pb, 0) == KW_OK);
    CHECK(kw_blockdev_from_partition(user, &pb, 0) == KW_OK);
    boot_blocks = 0;                                        /* a device without boot areas / 부트 영역이 없는 장치 */
    CHECK(kw_part_geometry(fw_b, &g) == KW_EINVAL && kw_part_geometry(user, &g) == KW_OK);
    CHECK(kw_storage_attach() == KW_EINVAL && kw_part_read(bl1, 0, buf, 1) == KW_EINVAL && kw_part_geometry(bl1, &g) == KW_EINVAL);
    boot_blocks = BOOT_BLOCKS;
    CHECK(kw_storage_attach() == KW_OK && kw_part_geometry(bl1, &g) == KW_OK);
    sec_count = USER_BLOCKS - 1;
    CHECK(kw_blockdev_from_partition(user, &pb, 0) == KW_EINVAL && kw_blockdev_from_partition(fw_b, &pb, 0) == KW_OK);
    sec_count = USER_BLOCKS;
    result = KW_ENODEV;
    CHECK(kw_part_geometry(user, &g) == KW_ENODEV && kw_blockdev_from_partition(user, &pb, 0) == KW_ENODEV);
    /* Nobody can say how large it is: nothing goes through its partitions, and the first call that can asks again.
     * 크기를 알 수 없어 파티션을 통한 요청이 모두 차단된다. 크기를 다시 물을 수 있는 첫 호출에서 재확인한다. */
    CHECK(kw_storage_attach() == KW_ENODEV && kw_part_erase(user, 0, 1) == KW_ENODEV && last.what == 'i');
    result = KW_OK;
    CHECK(kw_part_read(user, 1, buf, 1) == KW_OK && LAST('r', KW_EMMC_AREA_USER, 0x801u, 1));
}

static void test_sync_all(void)
{
    struct tblk_data *t = kw_dev_t0.data;

    CHECK(kw_storage_sync_all() == KW_OK && quiesced == 3 && t->syncs == 1);        /* the host without partitions, too
         * 파티션이 없는 호스트도 포함한다 */
    quiesce_result[0] = KW_ENODEV;                          /* a host that is not ready is no error
                                                             * 호스트가 준비되지 않아도 오류는 아니다 */
    CHECK(kw_storage_sync_all() == KW_OK && t->syncs == 2);
    quiesce_result[0] = KW_EIO;
    quiesce_result[1] = KW_ETIMEOUT;
    quiesced = 0;
    CHECK(kw_storage_sync_all() == KW_EIO && quiesced == 3 && t->syncs == 3);
}

int main(void)
{
    kw_sim_bus_reset();
    kw_stub_reset();
    kw_stub_start();
    CHECK(kw_dev_init(0) == 0 && kw_dev_init(1) == 0);
    CHECK(kw_part_find(4) == fw_b && kw_part_find(8) == user && kw_part_find(9) == NULL);
    test_calls();
    test_geometry();
    test_sync_all();
    return summary();
}
