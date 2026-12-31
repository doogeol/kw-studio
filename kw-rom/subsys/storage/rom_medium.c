/* kw-rom: medium layer. Turns "block n of slot s" into a place on the medium that is open (contract 3). Which media a ROM
 * contains is fixed by the devicetree of the board (KW_DT_BOOT_EMMC, KW_DT_BOOT_NOR, KW_DT_BOOT_STREAM): the conditions below
 * are constants, so the branch of a medium that the board does not have disappears. Its device, KW_DEV_BOOT_..., then does not
 * exist: a use that is left over is an error of the linker (include/kw/device.h).
 * kw-rom의 매체 계층이다. “slot s의 블록 n”을 열린 매체의 위치로 변환한다(규약 3). ROM에서 지원하는 매체는 보드의
 * devicetree(KW_DT_BOOT_EMMC, KW_DT_BOOT_NOR, KW_DT_BOOT_STREAM)가 정한다. 아래 조건은 상수이므로 보드에 없는 매체의 분기는
 * 사라진다. 이때 해당 장치 KW_DEV_BOOT_...도 없으므로 참조가 남으면 링크 오류다(include/kw/device.h). */
#include <kw/driver.h>
#include <kw/boot_share.h>
#include <kw/block.h>
#include <kw/storage.h>
#include <kw/stream.h>
#include <kw/typed.h>

/* The medium opened last, twice, the second time inverted. A stray write to one of them must not send a read to another
 * medium: when they differ there is none, and every function here refuses.
 * 마지막으로 연 매체를 두 번 저장하되 두 번째는 반전한다. 잘못된 쓰기로 한쪽이 손상돼도 다른 매체로 읽기 요청을 보내지 않도록
 * 두 값이 맞지 않으면 열린 매체가 없는 것으로 보고 여기의 모든 함수가 거부한다. */
KW_HOST_STATIC uint32_t medium_is[2];

static uint32_t medium_cur(void)
{
    return medium_is[0] != ~medium_is[1] ? 0u : medium_is[0];
}

static const uint16_t slot_blk[5] = { 0, 0, 128, 256, 1152 };   /* first block of slot 1..4: NOR, and eMMC user area + 2048
                                                                 * slot 1..4의 첫 블록이다. NOR 기준이며 eMMC 사용자 영역에서는
                                                                 * 2048을 더한다. */
static const uint16_t slot_len[5] = {                           /* blocks of each; the stream: the file of the largest image
                                                                 * 각 매체의 블록 수다. 스트림은 가장 큰 이미지 파일 기준이다. */
    KW_SLOT_FW >> 9, KW_SLOT_BL1 >> 9, KW_SLOT_BL1 >> 9, KW_SLOT_FW >> 9, KW_SLOT_FW >> 9
};
_Static_assert(2u * (KW_SLOT_BL1 + KW_SLOT_FW) == KW_ROM_NOR_CEIL, "the slots end where the driver of the NOR stops");
_Static_assert((KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER ? 2048u + (KW_ROM_NOR_CEIL >> 9) : (KW_SLOT_BL1 + KW_SLOT_FW) >> 9) ==
               KW_ROM_LBA_CEIL, "the slots end where the driver of the eMMC stops");
_Static_assert(KW_ROM_LBA_FLOOR + ((KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER ? KW_ROM_NOR_CEIL : KW_SLOT_BL1 + KW_SLOT_FW) >> 9) ==
               KW_ROM_LBA_CEIL, "the slots begin where the driver of the eMMC begins");

int medium_open(uint32_t m)
{
    int result = -1;

    if (KW_DT_BOOT_EMMC && m == KW_DT_BOOT_EMMC) {
        result = kw_mmc_init(KW_HANDLE(BOOT_MMC));
        if (result)
            result = kw_mmc_init(KW_HANDLE(BOOT_MMC));
    } else if (KW_DT_BOOT_NOR && m == KW_MEDIUM_NOR) {
        result = kw_flash_init(KW_HANDLE(BOOT_FLASH));
    } else if (KW_DT_BOOT_STREAM && m == KW_MEDIUM_STREAM) {
        stream_open();
        result = 0;
    }
    /* Publish a medium only on success, including after a retry.
     * 재시도를 포함해 열기에 성공한 매체만 기록한다. */
    medium_is[0] = result ? 0u : m;
    medium_is[1] = ~medium_is[0];
    return result;
}

int medium_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst)
{
    uint32_t medium_now = medium_cur();

    if (slot > 4u || !span_ok(blk, n, slot_len[slot]))
        return -1;                      /* whatever a header said: no read leaves its slot
                                         * 헤더 내용과 무관하게 읽기가 slot 밖으로 나가지 않는다 */
    /* A valid empty range does no work. Check the open medium and its slot before even feeding the watchdog.
     * 유효한 빈 범위는 그대로 끝낸다. 워치독 갱신보다 먼저 현재 보드의 매체와 슬롯을 확인한다. */
    if (!n)
        return 0;
    if (slot) {
        if ((!KW_DT_BOOT_EMMC || medium_now != KW_DT_BOOT_EMMC) && (!KW_DT_BOOT_NOR || medium_now != KW_MEDIUM_NOR))
            return -1;
    } else if (!KW_DT_BOOT_STREAM || medium_now != KW_MEDIUM_STREAM) {
        return -1;
    }
    for (; n; n--, blk++, dst += 512) {
        kw_wdt_feed();
        if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && medium_now == KW_MEDIUM_EMMC_BOOT) {
            if (kw_mmc_read(KW_HANDLE(BOOT_MMC), 2u - (slot & 1u), slot > 2u ? 128u : 0u, blk, dst))
                return -1;
        } else if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER && medium_now == KW_MEDIUM_EMMC_USER) {
            if (kw_mmc_read(KW_HANDLE(BOOT_MMC), 0, 2048u + slot_blk[slot], blk, dst))
                return -1;
        } else if (KW_DT_BOOT_NOR && medium_now == KW_MEDIUM_NOR) {
            if (kw_flash_read(KW_HANDLE(BOOT_FLASH), slot_blk[slot], blk, dst))
                return -1;
        } else if (!(KW_DT_BOOT_STREAM && medium_now == KW_MEDIUM_STREAM) || stream_read(blk, dst)) {
            return -1;
        }
    }
    return 0;
}

_Static_assert(KW_ROM_NOR_CEIL == 0x100000u, "medium_repeats(): the partner of a block is half of the slots away, 1024 blocks");

/* A NOR ignores the address bits above its size: one of 512 KiB or less shows every block again 0x80000 bytes further on.
 * NOR는 용량보다 높은 주소 비트를 무시한다. 512 KiB 이하이면 모든 블록이 0x80000바이트 뒤에서 다시 보인다. */
static int read_partner(uint32_t slot)
{
    return slot - 1u > 3u || kw_flash_read(KW_HANDLE(BOOT_FLASH), slot_blk[slot] ^ 1024u, 0, rom_blk);
}

#ifdef board_boot_policy
/* No fixed magic or CRC position in a product header. Let the adapter compare the whole block. */
int medium_read_partner(uint32_t slot)
{
    if (!(KW_DT_BOOT_NOR && medium_cur() == KW_MEDIUM_NOR))
        return 0;
    return read_partner(slot) ? -1 : 1;
}
#endif

int medium_repeats(uint32_t slot, const struct kw_img_hdr *h)
{
    const uint32_t *w = (const void *)rom_blk;

#ifdef board_boot_policy
    int probe = medium_read_partner(slot);
    if (probe <= 0)
        return probe != 0;
#else
    if (!(KW_DT_BOOT_NOR && medium_cur() == KW_MEDIUM_NOR))
        return 0;
    if (read_partner(slot))
        return 1;
#endif
    return w[0] == h->magic && w[31] == h->hdr_crc;
}

void medium_close(void)
{
    uint32_t medium_now = medium_cur();

    /* The name of the medium is lost: the device has to be idle all the same, but a host that was never started may have no clock.
     * 매체 이름이 사라졌다. 그래도 장치는 유휴 상태여야 하지만 한 번도 시작하지 않은 호스트는 클럭이 없을 수 있다. */
    medium_is[0] = medium_is[1] = 0;
    if (KW_DT_BOOT_EMMC && (medium_now == KW_DT_BOOT_EMMC || (!medium_now && kw_mmc_known()))) {
        kw_mmc_done(KW_HANDLE(BOOT_MMC));           /* CMD0: device idle, user area selected
                                                 * CMD0로 장치를 유휴 상태에 두고 사용자 영역을 선택한다. */
    } else if (KW_DT_BOOT_STREAM && medium_now == KW_MEDIUM_STREAM) {
        stream_reply(1, 0);
    }
}
