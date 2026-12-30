/**
 * @file
 * \~english @brief eMMC host controller. One data line, single blocks, polling.
 * \~korean  @brief eMMC 호스트 컨트롤러다. 데이터 선 하나로 단일 블록을 폴링한다.
 */
#ifndef KW_DRIVERS_MMC_H
#define KW_DRIVERS_MMC_H
#include <kw/class.h>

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
    return kw_dev_is(dev, KW_CLASS_MMC) ? KW_API(dev, struct kw_mmc_ops)->init(dev) : -1;
}

KW_INLINE int kw_mmc_host_clock(const struct kw_device *dev, uint32_t div)
{
    return kw_dev_is(dev, KW_CLASS_MMC) ? KW_API(dev, struct kw_mmc_ops)->set_clock(dev, div) : -1;
}

KW_INLINE int kw_mmc_host_cmd(const struct kw_device *dev, uint32_t i, uint32_t arg, uint32_t *resp)
{
    const struct kw_mmc_ops *o;

    if (i >= KW_MMC_NCMD || !kw_dev_is(dev, KW_CLASS_MMC))
        return -1;
    o = KW_API(dev, struct kw_mmc_ops);

    return o->cmd(dev, o->word[i], arg, resp);
}

KW_INLINE int kw_mmc_host_read512(const struct kw_device *dev, uint8_t *dst)
{
    return kw_dev_is(dev, KW_CLASS_MMC) ? KW_API(dev, struct kw_mmc_ops)->read512(dev, dst) : -1;
}

KW_INLINE int kw_mmc_host_write512(const struct kw_device *dev, const uint8_t *src)
{
    return kw_dev_is(dev, KW_CLASS_MMC) ? KW_API(dev, struct kw_mmc_ops)->write512(dev, src) : -1;
}
#endif
