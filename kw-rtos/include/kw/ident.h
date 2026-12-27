/**
 * @file
 * \~english @brief kw-rtos: who this image is.
 *           KW_CFG_IMAGE_INFO=1 puts 28 bytes of facts and the build id of the linker into the image, one behind the other, where
 *           a tool finds them in the ELF file, in the .bin and in the RAM of a chip.
 * \~korean  @brief kw-rtos 이미지의 식별 정보다.
 *           KW_CFG_IMAGE_INFO=1이면 도구가 ELF 파일, .bin과 칩 RAM에서 찾을 수 있도록 28바이트의 정보와 링커의 빌드 ID를 이미지에
 *           이어서 넣는다.
 */
#ifndef KW_IDENT_H
#define KW_IDENT_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_version.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KW_IMAGE_INFO_MAGIC     0x4949574Bu /**<
     * \~english @brief bytes 4B 57 49 49, "KWII"
     * \~korean  @brief 바이트 4B 57 49 49, "KWII"
     */
/**
 * \~english @brief Bits of kw_image_info.flags.
 * \~korean  @brief kw_image_info.flags의 비트
 */
#define KW_IMAGE_F_DIRTY        0x0001u     /**<
     * \~english @brief built from a work tree with changes
     * \~korean  @brief 변경 사항이 있는 작업 트리에서 빌드했다.
     */
#define KW_IMAGE_F_PLACEHOLDER  0x0002u     /**<
     * \~english @brief the devicetree says kw,placeholder: numbers of a chip that nobody has checked
     * \~korean  @brief devicetree의 kw,placeholder는 검증하지 않은 칩 수치라는 뜻이다.
     */
#define KW_IMAGE_F_NO_SOURCE    0x0004u     /**<
     * \~english @brief no commit id was available at build time
     * \~korean  @brief 빌드할 때 커밋 ID를 얻지 못했다.
     */

/**
 * \~english @brief The facts of a build: 28 bytes, little endian, in section .kw_info.
 *           The note with the build id, 36 bytes, follows.
 * \~korean  @brief 빌드 정보는 .kw_info 섹션의 28바이트로 리틀 엔디언이다.
 *           뒤에 빌드 ID를 담은 36바이트 note가 온다.
 */
struct kw_image_info {
    uint32_t magic;                 /**<
         * \~english @brief 0  KW_IMAGE_INFO_MAGIC
         * \~korean  @brief 오프셋 0 KW_IMAGE_INFO_MAGIC
         */
    uint8_t  size;                  /**<
         * \~english @brief 4  28
         * \~korean  @brief 오프셋 4 값 28
         */
    uint8_t  cpu;                   /**<
         * \~english @brief 5  KW_CPU_KIND_* of the build (kw/cpu_kind.h)
         * \~korean  @brief 5 빌드의 KW_CPU_KIND_*(kw/cpu_kind.h)
         */
    uint16_t flags;                 /**<
         * \~english @brief 6  KW_IMAGE_F_*
         * \~korean  @brief 오프셋 6 KW_IMAGE_F_*
         */
    uint32_t kw_version;            /**<
         * \~english @brief 8  KW_VERSION_NUMBER
         * \~korean  @brief 오프셋 8 KW_VERSION_NUMBER
         */
    uint32_t image_version;         /**<
         * \~english @brief 12  KW_CFG_BOOT_VERSION: the version field of the image header
         * \~korean  @brief 12 KW_CFG_BOOT_VERSION은 이미지 헤더의 버전 필드다.
         */
    uint32_t source_id;             /**<
         * \~english @brief 16  first 8 hex digits of the commit id as a number; 0 unknown
         * \~korean  @brief 16 커밋 ID 앞 8자리 16진수를 숫자로 저장한다.
         *           0이면 미상이다.
         */
    uint16_t chip_id;               /**<
         * \~english @brief 20  chip id of the build; 0: the board has no boot ids
         * \~korean  @brief 20 빌드의 칩 ID다.
         *           0이면 보드에 부팅 ID가 없다.
         */
    uint16_t board_id;              /**<
         * \~english @brief 22  board id of the build
         * \~korean  @brief 22 빌드의 보드 ID
         */
    uint32_t tick_hz;               /**<
         * \~english @brief 24  KW_CFG_TICK_HZ: what a tick in a line of the log or of the command status means
         * \~korean  @brief 24 KW_CFG_TICK_HZ는 로그나 status 명령의 출력 행에서 한 tick이 뜻하는 시간의 기준이다.
         */
};

#if KW_CFG_IMAGE_INFO
/**
 * \~english @brief The block of this image, defined by component diag.
 *           Constant: any context, fault handlers included.
 * \~korean  @brief diag 컴포넌트가 정의하는 이 이미지의 블록이다.
 *           상수이므로 fault 핸들러를 포함한 모든 문맥에서 쓴다.
 */
extern const struct kw_image_info kw_image_info;
/**
 * \~english @brief The 20 bytes of the build id, a symbol of the linker script.
 * \~korean  @brief 링커 스크립트 심볼인 빌드 ID 20바이트
 */
extern const uint8_t __kw_build_id[20];
/**
 * \~english @brief The 20 bytes of the GNU build id of this image.
 *           Any context, fault handlers included.
 * \~korean  @brief 이 이미지의 GNU 빌드 ID 20바이트다.
 *           fault 핸들러를 포함해 모든 문맥에서 쓴다.
 */
static inline const uint8_t *kw_build_id(void) { return __kw_build_id; }
struct kw_mline;
/**
 * \~english @brief Writes the machine line that names this image, "$KV,..." with its line feed, into *m (kw/mline.h; the image
 *           needs component mline and crc).
 *           The fields: kw_version, image_version, the first and the second four bytes of the build id, source_id, flags, chip_id
 *           << 16 | board_id, cpu, tick_hz. Returns the number of characters in m->buf. Any context.
 * \~korean  @brief 이 이미지를 식별하는 기계 판독용 행 "$KV,..."와 줄바꿈을 *m에 쓴다(kw/mline.h, 이미지에 mline과 crc 컴포넌트
 *           필요).
 *           필드는 kw_version, image_version, 빌드 ID의 첫 4바이트와 다음 4바이트, source_id, flags, chip_id << 16 | board_id,
 *           cpu, tick_hz다. m->buf의 문자 수를 반환한다. 모든 문맥에서 쓴다.
 */
uint32_t kw_ident_line(struct kw_mline *m);
/**
 * \~english @brief The first four bytes of the build id as a number whose hex text is that of the first 8 digits of the id; 0
 *           without KW_CFG_IMAGE_INFO.
 *           Any context, fault handlers included.
 * \~korean  @brief 빌드 ID의 첫 4바이트를 16진수로 표시했을 때 ID의 앞 8자리와 같은 숫자로 반환한다.
 *           KW_CFG_IMAGE_INFO가 없으면 0이다. fault 핸들러를 포함한 모든 문맥에서 쓴다.
 */
static inline uint32_t kw_build_word(void)
{
    return ((uint32_t)__kw_build_id[0] << 24) | ((uint32_t)__kw_build_id[1] << 16) |
           ((uint32_t)__kw_build_id[2] << 8) | __kw_build_id[3];
}
#else
static inline uint32_t kw_build_word(void) { return 0u; }
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_IDENT_H / KW_IDENT_H 끝 */
