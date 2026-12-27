/**
 * @file
 * \~english @brief kw-rom: device class "mmc": an eMMC device on a host controller.
 *           Results: 0 = done, -1 = failed.
 * \~korean  @brief kw-rom의 mmc 장치 클래스다.
 *           호스트 컨트롤러에 연결한 eMMC 장치를 다룬다. 0은 완료, -1은 실패다.
 */
#ifndef KW_DRIVERS_MMC_H
#define KW_DRIVERS_MMC_H
#include <kw/device.h>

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
KW_INLINE int kw_mmc_host_init(const struct kw_device *dev) { return KW_API(dev, struct kw_mmc_ops)->init(dev); }
KW_INLINE int kw_mmc_host_clock(const struct kw_device *dev, uint32_t div)
{ return KW_API(dev, struct kw_mmc_ops)->set_clock(dev, div); }
KW_INLINE int kw_mmc_host_read512(const struct kw_device *dev, uint8_t *dst)
{ return KW_API(dev, struct kw_mmc_ops)->read512(dev, dst); }
KW_INLINE int kw_mmc_host_cmd(const struct kw_device *dev, uint32_t i, uint32_t arg, uint32_t *resp)
{ const struct kw_mmc_ops *o = KW_API(dev, struct kw_mmc_ops); return o->cmd(dev, o->word[i], arg, resp); }

/**
 * \~english @brief The eMMC device on a host: drivers/mmc/mmc_core.c, the only user of the four calls above.
 * \~korean  @brief 호스트에 연결된 eMMC 장치다.
 *           위 네 함수를 호출하는 곳은 drivers/mmc/mmc_core.c뿐이다.
 */
/**
 * \~english @brief Host reset, supply ramp, CMD0, CMD1 (about 1 s at most), CMD2, CMD3, CMD7, transfer clock.
 *           Nothing protects the answer "byte addressing": such a device has to refuse a CMD17 at KW_ROM_LBA_ODD, and all of it
 *           is done a second time. Overwrites rom_blk.
 * \~korean  @brief 호스트 리셋, 전원 상승, CMD0, CMD1(최대 약 1 s), CMD2, CMD3, CMD7, 전송 클록 순이다.
 *           ‘바이트 주소 지정’ 응답에는 보호 장치가 없다. 이런 장치는 KW_ROM_LBA_ODD에서 CMD17을 거부해야 하며 전체 절차를 한 번
 *           더 수행한다. rom_blk를 덮어쓴다.
 */
int  kw_mmc_init(const struct kw_device *dev);
/**
 * \~english @brief Block blk of the slot that begins at block first of area 0 (user area), 1 or 2 (boot area): selects the area
 *           when it changes (CMD6 + CMD13), then CMD17; before a block whose number is a multiple of 512, one more CMD17
 *           for the second block behind it.
 *           After any error once more from a new kw_mmc_init(). Another area, first outside of the slots (KW_ROM_LBA_FLOOR,
 *           KW_ROM_LBA_CEIL), or a block behind their end: -1, and nothing is sent.
 * \~korean  @brief area 0(사용자 영역), 1 또는 2(부팅 영역)의 블록 first에서 시작하는 slot의 블록 blk를 읽는다.
 *           영역이 바뀌면 CMD6 + CMD13으로 영역을 선택한다. 읽기에는 CMD17을 쓴다. 블록 번호가 512의 배수면 CMD17을 한 번 더 보내
 *           두 블록 뒤를 먼저 읽는다. 오류가 나면 kw_mmc_init()부터 한 번 더 시도한다. 다른 area를 지정하거나 first가 slot
 *           범위(KW_ROM_LBA_FLOOR, KW_ROM_LBA_CEIL)를 벗어나거나 블록이 범위 끝을 넘으면 아무것도 보내지 않고 -1을 반환한다.
 */
int  kw_mmc_read(const struct kw_device *dev, uint32_t area, uint32_t first, uint32_t blk, uint8_t *dst);
int  kw_mmc_known(void);                                /**<
     * \~english @brief 1 = a device was identified, so its host has a clock
     * \~korean  @brief 1이면 장치 식별을 마쳤으므로 호스트에 클록이 공급된다.
     */
void kw_mmc_done(const struct kw_device *dev);          /**<
     * \~english @brief CMD0: device idle, user area selected
     * \~korean  @brief CMD0로 장치를 유휴 상태에 두고 사용자 영역을 선택한다.
     */
#endif
