/* T17: no I/O, trial record or watchdog service for an inactive medium or an unrelated slot.
 * T17: 닫힌 매체와 다른 매체의 슬롯은 장치, 시험 기록, 워치독에 접근하기 전에 거절한다. */
#include "host.h"
#include <kw/typed.h>

static uint32_t source;

static void denied(uint32_t slot)
{
    uint32_t at = device_accesses(), feeds = kicks_seen;

    CHECK(!medium_read(slot, 0, 0, bl1_blk), "empty range");
    CHECK(medium_read(slot, 0, 1, bl1_blk) == -1, "read slot %u", slot);
    CHECK(device_accesses() == at && kicks_seen == feeds, "access on rejected read of slot %u", slot);
}

static void inactive(void)
{
    uint32_t at = device_accesses(), feeds = kicks_seen;

    CHECK(!medium_cur(), "still active");
    denied(3);
    denied(0);
    CHECK(medium_mark(3, 32) == -1, "trial mark without a medium");
    medium_close();
    CHECK(device_accesses() == at && kicks_seen == feeds, "mark or repeated close reached the device");
}

static void close_twice(void)
{
    CHECK(!medium_open(source) && medium_cur() == source, "open");
    denied(source == KW_MEDIUM_STREAM ? 3u : 0u);
    denied(1);
    denied(2);
    CHECK(medium_close() == source, "closed medium for handoff");
    CHECK(!uart_out_n, "acknowledged an unverified stream");
    inactive();
    CHECK(!medium_open(source), "reopen");
    medium_close();
    inactive();
}

static void failed(void)
{
    CHECK(medium_open(source) == -1, "unexpected success");
    inactive();
}

static void replaced(void)
{
    CHECK(!medium_open(source), "open source");
    CHECK(medium_open(UINT32_MAX) == -1, "accepted unknown medium");
    if (source < KW_MEDIUM_NOR)
        CHECK(!kw_mmc_known() && emmc_seen.last == 0, "replaced eMMC is still selected");
    inactive();
}

static void typed_read(void)
{
    kw_flash_t flash = kw_flash_bind(KW_HANDLE(BOOT_FLASH), KW_DEV_BOOT_FLASH);
    const uint8_t *data = slot_ptr(KW_MEDIUM_NOR, 3);

    CHECK(!medium_open(KW_MEDIUM_NOR), "open NOR");
    CHECK(!kw_flash_read(KW_HANDLE(BOOT_FLASH), 256u, 0u, bl1_blk) && !memcmp(data, bl1_blk, 512), "fixed role");
    memset(bl1_blk, 0xCC, 512);
    CHECK(!kw_flash_read(flash, 256u, 0u, bl1_blk) && !memcmp(data, bl1_blk, 512), "bound pointer");
    medium_close();
}

static void read_timeout(void)
{
    CHECK(!medium_open(KW_MEDIUM_NOR), "open NOR");
    bl1_blk[511] = 0x5A;
    CHECK(medium_read(3, 0, 1, bl1_blk) == -1, "stalled SPI");
    CHECK(bl1_blk[511] == 0x5A, "copied the timeout as a byte");
    medium_close();
}

static void wrong_area(void)
{
    uint32_t at, feeds;

    CHECK(!medium_open(source), "open eMMC");
    at = device_accesses();
    feeds = kicks_seen;
    CHECK(kw_mmc_read(KW_DEV_BOOT_MMC, source == 1 ? 0 : 1, KW_BL1_LBA_FLOOR, 0, bl1_blk) == -1,
          "read an area outside the selected layout");
    kw_mmc_done(KW_DEV_BOOT_FLASH);
    CHECK(kw_mmc_write(KW_DEV_BOOT_FLASH, source == 1 ? 1 : 0, KW_BL1_LBA_ODD, bl1_blk, 32) == -1, "foreign writer");
    CHECK(kw_mmc_known() && device_accesses() == at && kicks_seen == feeds, "wrong call affected active eMMC");
    CHECK(!medium_read(3, 0, 1, bl1_blk), "lost active eMMC");
    medium_close();
}

static void exercise(const char *name, void (*fn)(void))
{
    t_case("%s, medium %u", name, source);
    rom_block(source, 1, 1, 0);
    run_part(fn);
}

void t17_lifetime(void)
{
    for (source = 1; source <= 4; ++source) {
        opt_default();
        t_opt.stream = 1;
        if (source < 4) {
            CHECK(use_medium(source), "test configuration");
            put_confirmed_pair(source);
        }
        exercise("wrong slot, close twice, reopen", close_twice);
        if (source == KW_MEDIUM_STREAM)
            continue;
        exercise("lost selection", replaced);
        if (source == KW_MEDIUM_NOR) {
            exercise("read by role and pointer", typed_read);
            nor_k.bad_block = 256;
            exercise("last byte timed out", read_timeout);
            nor_k.bad_block = 0;
            nor_k.absent = 1;
        } else {
            exercise("wrong eMMC area", wrong_area);
            emmc_k.absent = 1;
        }
        exercise("failed open", failed);
    }
}
