/* samples/emmc_fs on a medium that the test formats first: the sample itself never formats.
 * 테스트가 먼저 포맷한 매체에서 돌리는 samples/emmc_fs다. 예제 자체는 포맷하지 않는다. */
#include <kw/kw_fs.h>

static int format_and_mount(kw_fs_t *fs, const kw_blockdev_t *dev)
{
    int r = kw_fs_format(fs, dev);

    return r == KW_OK ? kw_fs_mount(fs, dev) : r;
}

#define kw_fs_mount(fs, dev) format_and_mount(fs, dev)
#include "../../../samples/emmc_fs/main.c"
