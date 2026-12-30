/**
 * @file
 * \~english @brief kw-rom: device class "mmc": an eMMC device on a host controller.
 *           Results: 0 = done, -1 = failed.
 * \~korean  @brief kw-rom의 mmc 장치 클래스다.
 *           호스트 컨트롤러에 연결한 eMMC 장치를 다룬다. 0은 완료, -1은 실패다.
 */
#ifndef KW_DRIVERS_MMC_H
#define KW_DRIVERS_MMC_H
#include <kw/class.h>

/**
 * \~english @brief The commands of contract 3.1, all that the ROM can send.
 *           CMD0_INIT is CMD0 behind the initial clocks.
 * \~korean  @brief 계약 3.1의 명령이 ROM이 보낼 수 있는 명령 전부다.
 *           CMD0_INIT은 초기 클록 뒤에 보내는 CMD0이다.
 */
enum { KW_MMC_CMD0_INIT, KW_MMC_CMD0, KW_MMC_CMD1, KW_MMC_CMD2, KW_MMC_CMD3, KW_MMC_CMD6, KW_MMC_CMD7, KW_MMC_CMD13,
       KW_MMC_CMD17, KW_MMC_NCMD };

/**
 * \~english @brief What a host driver offers to mmc_core.c.
 * \~korean  @brief 호스트 드라이버가 mmc_core.c에 제공하는 기능
 */
struct kw_mmc_ops {
    int (*init)(const struct kw_device *dev);   /**<
         * \~english @brief controller reset, power, identification clock; never waits for DAT0
         * \~korean  @brief 컨트롤러 리셋, 전원, 식별 클록을 설정한다.
         *           DAT0은 기다리지 않는다.
         */
    int (*set_clock)(const struct kw_device *dev, uint32_t div);        /**<
         * \~english @brief card clock divider in the IP's own encoding
         * \~korean  @brief IP 고유 형식으로 인코딩한 카드 클록 분주 값
         */
    int (*cmd)(const struct kw_device *dev, uint32_t word, uint32_t arg, uint32_t *resp);       /**<
         * \~english @brief waits for the answer and the end of busy; resp may be 0
         * \~korean  @brief 응답과 busy 해제를 기다린다.
         *           resp는 0이어도 된다.
         */
    int (*read512)(const struct kw_device *dev, uint8_t *dst);  /**<
         * \~english @brief data of the CMD17 just sent; dst word aligned
         * \~korean  @brief 방금 보낸 CMD17의 데이터다.
         *           dst는 워드 경계에 맞춘다.
         */
    uint32_t word[KW_MMC_NCMD];                 /**<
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
KW_INLINE int kw_mmc_host_read512(const struct kw_device *dev, uint8_t *dst)
{
    return kw_dev_is(dev, KW_CLASS_MMC) ? KW_API(dev, struct kw_mmc_ops)->read512(dev, dst) : -1;
}
KW_INLINE int kw_mmc_host_cmd(const struct kw_device *dev, uint32_t i, uint32_t arg, uint32_t *resp)
{
    const struct kw_mmc_ops *o;
    if (!kw_dev_is(dev, KW_CLASS_MMC) || i >= KW_MMC_NCMD)
        return -1;
    o = KW_API(dev, struct kw_mmc_ops);
    return o->cmd(dev, o->word[i], arg, resp);
}
#endif
