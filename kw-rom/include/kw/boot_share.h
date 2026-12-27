/**
 * @file
 * \~english @brief kw-rom: this project's own copy of what the boot contract fixes: numbers, codes, and the structures in RAM and
 *           on the media.
 *
 *           "contract n.m" in the comments of this project = clause n.m of the written boot contract, version 1.0, the only thing
 *           the ROM shares with the BL1 and the firmware. A ROM is frozen at tape-out, so none of these numbers can change for
 *           the chips that carry it.
 * \~korean  @brief kw-rom에서 쓰는 부팅 계약의 숫자, 코드, RAM 및 매체의 구조체 사본이다.
 *           이 프로젝트 주석의 ‘계약 n.m’은 ROM이 BL1, 펌웨어와 공유하는 유일한 문서인 부팅 계약 1.0의 n.m항이다. 테이프아웃 때
 *           ROM이 확정되므로 해당 ROM을 넣은 칩에서는 이 숫자를 하나도 바꿀 수 없다.
 */
#ifndef KW_BOOT_SHARE_H
#define KW_BOOT_SHARE_H
#include <stddef.h>
#include <stdint.h>
#include <devicetree_facts.h>
#include <kw/reg.h>

#define KW_IMG_MAGIC     0x474D494Bu
#define KW_IMG_TYPE_BL1  1u
#define KW_IMG_TYPE_FW   2u
#define KW_SLOT_BL1      0x10000u
#define KW_SLOT_FW       0x70000u
/**
 * \~english @brief Where the slots end (contract 3): the first byte behind them on a SPI NOR, the first block behind them in the
 *           user area or in a boot area.
 *           The drivers send no address from there on, whatever the layers above them ask for.
 * \~korean  @brief slot 영역의 끝(계약 3)이다.
 *           SPI NOR에서는 바로 다음 바이트, 사용자 영역이나 부트 영역에서는 바로 다음 블록이다. 상위 계층의 요청과 관계없이
 *           드라이버는 이 주소부터는 전송하지 않는다.
 */
#define KW_ROM_NOR_CEIL  0x100000u
#define KW_ROM_LBA_CEIL  (KW_DT_BOOT_EMMC == 2 ? 4096u : 1024u)
/**
 * \~english @brief Where they begin on an eMMC for the ROM: the first block of slot 1.
 *           And the block behind it, whose number is no multiple of 512: a device with byte addresses refuses it as an address
 *           (kw_mmc_init()).
 * \~korean  @brief ROM에서 쓰는 eMMC slot 영역의 시작인 slot 1의 첫 블록과 그다음 블록이다.
 *           다음 블록 번호는 512의 배수가 아니어서 바이트 주소를 쓰는 장치는 이 값을 주소로 받지 않는다(kw_mmc_init()).
 */
#define KW_ROM_LBA_FLOOR (KW_DT_BOOT_EMMC == 2 ? 2048u : 0u)
#define KW_ROM_LBA_ODD   (KW_DT_BOOT_EMMC == 2 ? 2049u : 1u)
#define KW_K_CONFIRM     0x4B4F4B4Fu
#define KW_REQ_MAGIC     0x3151524Bu
#define KW_REQ_RECOVERY  0x10u
#define KW_REQ_ROUNDS    10u            /**<
     * \~english @brief rounds on the stream alone after a recovery request (contract 5.3)
     * \~korean  @brief 복구 요청 후 스트림만 시도하는 횟수(계약 5.3)
     */
#define KW_INFO_F_REQ    0x01u
#define KW_INFO_F_RECOVERY 0x02u
#define KW_INFO_F_WDT    0x04u
enum { KW_RJ_NONE, KW_RJ_BOOTED, KW_RJ_USABLE, KW_RJ_READ_HDR = 0x10, KW_RJ_MAGIC, KW_RJ_HDR_VERSION, KW_RJ_HDR_CRC,
       KW_RJ_TYPE, KW_RJ_FLAGS, KW_RJ_CPU, KW_RJ_IDENT, KW_RJ_RANGE, KW_RJ_MIN_ROM, KW_RJ_MIN_BL1, KW_RJ_ROLLBACK,
       KW_RJ_READ_PAYLOAD = 0x20, KW_RJ_PAYLOAD_CRC, KW_RJ_SIGNATURE };
enum { KW_MEDIUM_EMMC_BOOT = 1, KW_MEDIUM_EMMC_USER, KW_MEDIUM_NOR, KW_MEDIUM_STREAM };

struct kw_img_id { uint16_t chip, board; };
struct kw_img_hdr {
    uint32_t magic;
    uint8_t  hdr_version, type, cpu, n_ids;
    uint16_t flags_opt, flags_req;
    uint32_t payload_size, load_addr, entry, version, rollback, min_bl1;
    uint16_t min_rom, sig_size;
    uint32_t stamp, payload_crc;
    struct kw_img_id ids[8];
    uint32_t reserved[11];
    uint32_t hdr_crc;
};
_Static_assert(sizeof(struct kw_img_hdr) == 128 && offsetof(struct kw_img_hdr, hdr_crc) == 124, "image header");

struct kw_share {
    volatile uint32_t vectors;
    uint32_t version, rom;
    uint8_t  medium, reset, cores, flags;
    uint8_t  bl1_slot, bl1_how, fw_slot, fw_how;
    uint8_t  reject[4];
    uint32_t bl1_version, clk_hz, crc;
    uint32_t req_magic, req_cmd, req_check;
};
_Static_assert(sizeof(struct kw_share) == 48 && offsetof(struct kw_share, crc) == 32, "share block");
#define SHARE ((struct kw_share *)ram_ptr(KW_DT_DATA_RAM_BASE))
#endif
