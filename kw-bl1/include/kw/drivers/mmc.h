/**
 * @file
 * \~english @brief kw-bl1, class mmc: an eMMC host controller, and the eMMC device behind it (drivers/mmc/mmc_core.c), which is
 *           the only user of the host functions.
 *           One data line, single blocks, polling. Results: 0 = done, -1 = failed.
 * \~korean  @brief kw-bl1의 mmc 클래스다.
 *           eMMC 호스트 컨트롤러와 연결된 eMMC 장치(drivers/mmc/mmc_core.c)를 다룬다. 호스트 함수는 이 장치만 쓴다. 데이터 선
 *           하나로 단일 블록을 폴링한다. 0은 완료, -1은 실패다.
 */
#ifndef KW_DRIVERS_MMC_H
#define KW_DRIVERS_MMC_H
#include <kw/device.h>

/**
 * \~english @brief The commands BL1 sends: indices of kw_mmc_ops.word.
 *           CMD0_INIT is CMD0 behind the 74 clocks of the identification.
 * \~korean  @brief BL1이 보내는 명령으로 kw_mmc_ops.word의 인덱스다.
 *           CMD0_INIT은 식별용 클록 74회 뒤에 보내는 CMD0이다.
 */
enum { KW_MMC_CMD0_INIT, KW_MMC_CMD0, KW_MMC_CMD1, KW_MMC_CMD2, KW_MMC_CMD3, KW_MMC_CMD6, KW_MMC_CMD7, KW_MMC_CMD13,
       KW_MMC_CMD17, KW_MMC_CMD23, KW_MMC_CMD24, KW_MMC_CMD25, KW_MMC_NCMD };

struct kw_mmc_ops {
    int (*init)(const struct kw_device *dev);                           /**<
         * \~english @brief controller from reset; never waits for DAT0
         * \~korean  @brief 컨트롤러를 리셋부터 시작한다.
         *           DAT0은 기다리지 않는다.
         */
    int (*set_clock)(const struct kw_device *dev, uint32_t div);        /**<
         * \~english @brief div in the encoding of the IP
         * \~korean  @brief IP 형식으로 인코딩한 div
         */
    int (*cmd)(const struct kw_device *dev, uint32_t word, uint32_t arg, uint32_t *resp);
    int (*read512)(const struct kw_device *dev, uint8_t *dst);          /**<
         * \~english @brief data phase of CMD17
         * \~korean  @brief CMD17의 데이터 단계
         */
    int (*write512)(const struct kw_device *dev, const uint8_t *src);   /**<
         * \~english @brief data phase of CMD24, CMD25 with the programming
         * \~korean  @brief 프로그래밍을 포함한 CMD24, CMD25의 데이터 단계
         */
    uint32_t word[KW_MMC_NCMD];                                         /**<
         * \~english @brief the host's own command word of each command
         * \~korean  @brief 각 명령에 해당하는 호스트 고유의 명령 워드
         */
};

KW_INLINE int kw_mmc_host_init(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_mmc_ops)->init(dev);
}

KW_INLINE int kw_mmc_host_clock(const struct kw_device *dev, uint32_t div)
{
    return KW_API(dev, struct kw_mmc_ops)->set_clock(dev, div);
}

KW_INLINE int kw_mmc_host_cmd(const struct kw_device *dev, uint32_t i, uint32_t arg, uint32_t *resp)
{
    const struct kw_mmc_ops *o = KW_API(dev, struct kw_mmc_ops);

    return o->cmd(dev, o->word[i], arg, resp);
}

KW_INLINE int kw_mmc_host_read512(const struct kw_device *dev, uint8_t *dst)
{
    return KW_API(dev, struct kw_mmc_ops)->read512(dev, dst);
}

KW_INLINE int kw_mmc_host_write512(const struct kw_device *dev, const uint8_t *src)
{
    return KW_API(dev, struct kw_mmc_ops)->write512(dev, src);
}

/**
 * \~english @brief The eMMC device.
 *           area = 0 user area, 1 or 2 boot area; selected when it changes (CMD6 + CMD13).
 * \~korean  @brief eMMC 장치다.
 *           area가 0이면 사용자 영역, 1 또는 2이면 부트 영역이다. 영역이 바뀔 때 선택한다(CMD6 + CMD13).
 */
/**
 * \~english @brief Host reset, CMD0, CMD1 (about 1 s at most), CMD2, CMD3, CMD7, transfer clock.
 *           Nothing protects the answer "byte addresses": such a device has to refuse a CMD17 at KW_BL1_LBA_ODD, and all of it is
 *           done a second time. Overwrites bl1_blk.
 * \~korean  @brief 호스트 리셋, CMD0, CMD1(최대 약 1 s), CMD2, CMD3, CMD7, 전송 클록 순이다.
 *           ‘바이트 주소’ 응답에는 보호 장치가 없다. 이런 장치는 KW_BL1_LBA_ODD에서 CMD17을 거부해야 하며 전체 절차를 한 번 더
 *           수행한다. bl1_blk를 덮어쓴다.
 */
int  kw_mmc_init(const struct kw_device *dev);
/**
 * \~english @brief Block blk of the slot that begins at block first; retried once from reset.
 *           Before a block whose number is a multiple of 512 the one behind it is read, too. Another area, first outside of the
 *           slots (KW_BL1_LBA_FLOOR, KW_BL1_LBA_CEIL), or a block behind their end: -1, and nothing is sent.
 * \~korean  @brief 블록 first에서 시작하는 slot의 블록 blk를 읽는다.
 *           리셋부터 한 번 재시도한다. 블록 번호가 512의 배수이면 그다음 블록도 먼저 읽는다. 다른 영역이거나 first가 slot
 *           범위(KW_BL1_LBA_FLOOR, KW_BL1_LBA_CEIL) 밖이거나 블록이 끝을 넘으면 아무것도 보내지 않고 -1을 반환한다.
 */
int  kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t first, uint32_t blk, uint8_t *dst);
/**
 * \~english @brief Sets the 4 bytes at off of the state record at block lba to those at rec + off.
 *           Everything else that is written comes from the device: the block is read again into rec just before. CMD23 (reliable)
 *           + CMD25, or CMD24; then CMD13. Never repeated; after an error the device is started again from reset, because a
 *           refused block can leave it in the receive state. Another block than the state records of slot 3 and 4, or an off that
 *           is no tried word: -1, and nothing is sent.
 * \~korean  @brief 블록 lba의 상태 레코드에서 off 위치의 4바이트를 rec + off의 값으로 바꾼다.
 *           직전에 블록을 rec로 다시 읽으므로 나머지는 장치에서 읽은 값 그대로 쓴다. CMD23(reliable) + CMD25 또는 CMD24 후
 *           CMD13을 보낸다. 재시도하지 않는다. 장치가 블록을 거부하면 수신 상태에 머물 수 있어 오류 후 리셋부터 다시 시작한다.
 *           slot 3, 4의 상태 레코드가 아닌 블록이거나 off가 tried 워드가 아니면 아무것도 보내지 않고 -1을 반환한다.
 */
int  kw_mmc_write(const struct kw_device *dev, uint32_t area, uint32_t lba, uint8_t *rec, uint32_t off);
int  kw_mmc_known(void);                            /**<
     * \~english @brief 1 = a device was identified, so its host has a clock
     * \~korean  @brief 1이면 장치 식별을 마쳤으므로 호스트에 클록이 공급된다.
     */
void kw_mmc_done(const struct kw_device *dev);      /**<
     * \~english @brief CMD0: the device is idle
     * \~korean  @brief CMD0로 장치를 유휴 상태로 둔다.
     */
#endif
