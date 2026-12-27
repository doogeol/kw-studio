#include "../21-uart/lesson.h"
#include <kw/drivers/flash.h>
#include <kw/kw_fs.h>
#include <kw/storage.h>
#include "devicetree_generated.h"

static kw_fs_t fs;
static kw_file_t file;
static struct kw_part_blockdev disk;

/* 0번 칩 선택은 플래시 전용이다. 1번은 일반 장치다. */
static int read_spi(void)
{
    const struct kw_spi_config bus = { .hz = 1000000, .bits = 8, .cs = 1 };
    uint8_t reply = 0, first = 0;
    const struct kw_spi_mem_op op = { .opcode = 0x3c, .data = &reply, .len = 1 };
    int r = kw_spi_mem(&kw_dev_spi0, &bus, &op);
    if (r != KW_OK)
        return r;
    r = kw_flash_read(&kw_dev_nor0, 1, &first, 1);
    if (r == KW_OK)
        (void)kw_printf("SPI CS1 = %02x, NOR[1] = %02x\n", (unsigned)reply, (unsigned)first);
    return r;
}

static int try_update(int sync)
{
    int r = kw_fs_open(&fs, &file, "/mode", KW_FS_O_WRONLY | KW_FS_O_TRUNC);
    if (r != KW_OK)
        return r;
    r = kw_fs_write(&file, "B", 1);
    if (r != 1) {
        (void)kw_fs_close(&file);
        return r < 0 ? r : KW_EIO;
    }
    if (sync && (r = kw_fs_sync(&file)) != KW_OK) {
        (void)kw_fs_close(&file);
        return r;
    }

    /* 정전 모의 실험. 여기서만 일부러 close를 건너뛴다. */
    r = kw_fs_mount(&fs, &disk.bd, 0);
    if (r != KW_OK)
        return r;
    char mode = 0;
    r = kw_fs_read_file(&fs, "/mode", &mode, 1);
    if (r != 1)
        return r < 0 ? r : KW_EIO;
    (void)kw_printf("sync %s 재마운트 → %c\n", sync ? "후" : "전", mode);
    return mode == (sync ? 'B' : 'A') ? KW_OK : KW_EIO;
}

int run_lesson(void)
{
    int r = read_spi();
    if (r != KW_OK)
        return r;
    const struct kw_partition *p = kw_part_find(KW_DT_PART_SCRATCH_INDEX);
    if (!p)
        return KW_ENODEV;
    r = kw_blockdev_from_partition(p, &disk, 1024);
    if (r != KW_OK)
        return r;
    (void)kw_printf("eMMC 실습 파티션 = %lu블록 × %lu바이트\n",
                    (unsigned long)disk.bd.block_count, (unsigned long)disk.bd.block_size);

    /* 이 이미지에서만 만든 빈 RAM 모델이다. 운영 데이터에는 포맷 금지. */
    r = kw_fs_format(&fs, &disk.bd);
    if (r == KW_OK)
        r = kw_fs_mount(&fs, &disk.bd, 0);
    if (r == KW_OK)
        r = kw_fs_write_file(&fs, "/mode", "A", 1);
    if (r == KW_OK)
        r = try_update(0);
    if (r == KW_OK)
        r = try_update(1);
    if (r == KW_OK)
        r = kw_fs_unmount(&fs);
    return r == KW_OK ? kw_storage_sync_all() : r;
}
