/* kw-bl1: the medium layer: turns "block n of slot s" into an address on the medium that is open (contract 3), and
 * writes the one thing BL1 ever writes, a word of a slot's state record. A medium that the board does not use costs
 * nothing: its branches are constant false.
 * kw-bl1의 매체 계층이다. "slot s의 블록 n"을 열린 매체의 주소로 바꾼다(규약 3). BL1이 유일하게 쓰는 값인 slot 상태 기록의 한
 * 워드를 쓴다. 보드가 사용하지 않는 매체의 분기는 항상 거짓이라 비용이 들지 않는다. */
#include <kw/bl1.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/mmc.h>
#include <kw/drivers/serial.h>

/* The options of kw_config.h, here because every BL1 has this file. The host tests have variables in their place.
 * 모든 BL1에 이 파일이 있으므로 kw_config.h 옵션을 여기에 둔다. 호스트 테스트에서는 변수로 대체한다. */
#ifndef KW_HOST_TEST
_Static_assert(KW_CFG_BL1_TRIALS >= 1 && KW_CFG_BL1_TRIALS <= 4, "KW_CFG_BL1_TRIALS is 1 to 4: the state record has four tried words");
_Static_assert(KW_CFG_BL1_TRIAL_WDT_S <= 255, "KW_CFG_BL1_TRIAL_WDT_S is 0 to 255 seconds");
_Static_assert(KW_CFG_BL1_ROUNDS >= 1, "KW_CFG_BL1_ROUNDS is at least 1: with 0 BL1 would never ask the ROM for its recovery");
_Static_assert(2u * (KW_SLOT_BL1 + KW_SLOT_FW) == KW_BL1_NOR_CEIL, "the slots end where the driver of the NOR stops");
_Static_assert((KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER ? 2048u + (KW_BL1_NOR_CEIL >> 9) : (KW_SLOT_BL1 + KW_SLOT_FW) >> 9) ==
               KW_BL1_LBA_CEIL, "the slots end where the driver of the eMMC stops");
_Static_assert(KW_BL1_LBA_FLOOR == (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER ? 2048u + (2u * KW_SLOT_BL1 >> 9) : KW_SLOT_BL1 >> 9),
               "the firmware slots begin where the driver of the eMMC begins");
#endif

/* The medium opened last, twice, the second time inverted. A stray write to one of them must not send a read or a write to another
 * medium: when they differ there is none, and every function here refuses.
 * 마지막으로 연 매체를 두 번 저장하며 두 번째 값은 반전한다. 잘못된 쓰기가 한쪽에 닿아도 다른 매체에 읽기나 쓰기를 보내면 안
 * 된다. 두 값이 맞지 않으면 열린 매체가 없는 것으로 보고 여기의 모든 함수가 요청을 거부한다. */
KW_HOST_STATIC uint32_t medium_is[2];

uint32_t medium_cur(void)
{
    return medium_is[0] != ~medium_is[1] ? 0u : medium_is[0];
}

static const uint16_t slot_blk[5] = { 0, 0, 128, 256, 1152 };   /* first block of slot 1..4: NOR, and eMMC user area + 2048
                                                                 * slot 1..4의 첫 블록이다. NOR 기준이며 eMMC 사용자 영역에서는
                                                                 * 2048을 더한다. */
/* Blocks BL1 may read of each: slot 1 and 2 are the ROM's; [0], the stream: the file of the largest image.
 * BL1이 각 slot에서 읽을 수 있는 블록 수다. slot 1과 2는 ROM용이다. 스트림인 [0]은 가장 큰 이미지 파일 기준이다. */
static const uint16_t slot_len[5] = { KW_SLOT_FW >> 9, 0, 0, KW_SLOT_FW >> 9, KW_SLOT_FW >> 9 };

int medium_open(uint32_t m)
{
    medium_is[0] = m;
    medium_is[1] = ~m;
    if (KW_DT_BOOT_EMMC && m == KW_DT_BOOT_EMMC)
        return kw_mmc_init(KW_DEV_BOOT_MMC) ? kw_mmc_init(KW_DEV_BOOT_MMC) : 0;     /* identification gets a second try as well
             * 식별도 한 번 더 시도한다. */
    if (KW_DT_BOOT_NOR && m == KW_MEDIUM_NOR)
        return kw_flash_init(KW_DEV_BOOT_FLASH);
    if (KW_DT_BOOT_STREAM && m == KW_MEDIUM_STREAM) {
        stream_open();
        return 0;
    }
    return -1;
}

int medium_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst)
{
    uint32_t medium_now = medium_cur();

    if (slot > 4u || !span_ok(blk, n, slot_len[slot]))
        return -1;                      /* whatever a header said: no read leaves its slot
                                         * 헤더 내용과 무관하게 읽기가 slot 밖으로 나가지 않는다 */
    for (; n; n--, blk++, dst += 512) {
        kw_wdt_feed();
        if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && medium_now == KW_MEDIUM_EMMC_BOOT) {
            if (kw_mmc_read(KW_DEV_BOOT_MMC, 2u - (slot & 1u), slot > 2u ? 128u : 0u, blk, dst))
                return -1;
        } else if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER && medium_now == KW_MEDIUM_EMMC_USER) {
            if (kw_mmc_read(KW_DEV_BOOT_MMC, 0, 2048u + slot_blk[slot], blk, dst))
                return -1;
        } else if (KW_DT_BOOT_NOR && medium_now == KW_MEDIUM_NOR) {
            if (kw_flash_read(KW_DEV_BOOT_FLASH, slot_blk[slot], blk, dst))
                return -1;
        } else if (!(KW_DT_BOOT_STREAM && medium_now == KW_MEDIUM_STREAM) || stream_read(blk, dst)) {
            return -1;
        }
    }
    return 0;
}

/* Sets one word of the state record of a slot: bl1_blk holds it at off, its offset in block 1.
 * slot 상태 기록의 한 워드를 설정한다. 블록 1 안의 오프셋인 off 위치에 해당 워드가 bl1_blk에 들어 있다. */
int medium_mark(uint32_t slot, uint32_t off)
{
    uint32_t medium_now = medium_cur();

    if (slot - 3u > 1u || off - 32u > 48u || (off & 15u))
        return -1;                      /* not one of the four tried words of a firmware slot
                                         * 펌웨어 slot의 시도 표시 워드 네 개 중 어디에도 해당하지 않는다. */
    if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_BOOT && medium_now == KW_MEDIUM_EMMC_BOOT)
        return kw_mmc_write(KW_DEV_BOOT_MMC, 2u - (slot & 1u), (slot > 2u ? 128u : 0u) + 1u, bl1_blk, off);
    if (KW_DT_BOOT_EMMC == KW_MEDIUM_EMMC_USER && medium_now == KW_MEDIUM_EMMC_USER)
        return kw_mmc_write(KW_DEV_BOOT_MMC, 0, 2048u + slot_blk[slot] + 1u, bl1_blk, off);
    if (KW_DT_BOOT_NOR && medium_now == KW_MEDIUM_NOR)
        return kw_flash_program(KW_DEV_BOOT_FLASH, ((uint32_t)slot_blk[slot] << 9) + 512u + off, bl1_blk + off, 4);
    return -1;
}

_Static_assert(KW_BL1_NOR_CEIL == 0x100000u, "medium_repeats(): the partner of a block is half of the slots away, 1024 blocks");

/* A NOR ignores the address bits above its size: one of 512 KiB or less shows every block again 0x80000 bytes further on.
 * NOR는 용량보다 높은 주소 비트를 무시한다. 512 KiB 이하이면 모든 블록이 0x80000바이트 뒤에서 다시 보인다. */
int medium_repeats(uint32_t slot, const struct kw_img_hdr *h)
{
    const uint32_t *w = (const void *)bl1_blk;

    if (!(KW_DT_BOOT_NOR && medium_cur() == KW_MEDIUM_NOR))
        return 0;
    return slot - 1u > 3u || kw_flash_read(KW_DEV_BOOT_FLASH, slot_blk[slot] ^ 1024u, 0, bl1_blk) ||
           (w[0] == h->magic && w[31] == h->hdr_crc);
}

void medium_close(void)
{
    uint32_t medium_now = medium_cur();

    /* The name of the medium is lost: the device has to be idle all the same, but a host that was never started may have no clock.
     * 매체 이름이 사라졌다. 그래도 장치는 유휴 상태여야 하지만 한 번도 시작하지 않은 호스트는 클럭이 없을 수 있다. */
    if (KW_DT_BOOT_EMMC && (medium_now == KW_DT_BOOT_EMMC || (!medium_now && kw_mmc_known())))
        kw_mmc_done(KW_DEV_BOOT_MMC);   /* CMD0: device idle, user area selected
                                         * CMD0로 장치를 유휴 상태에 두고 사용자 영역을 선택한다. */
    else if (KW_DT_BOOT_STREAM && medium_now == KW_MEDIUM_STREAM) {
        kw_uart_putc(KW_DEV_RECOVERY_UART, 'K');
        kw_uart_flush(KW_DEV_RECOVERY_UART);            /* the firmware may set up the UART at once
                                                         * 펌웨어가 바로 UART를 설정할 수 있다. */
    }
}
