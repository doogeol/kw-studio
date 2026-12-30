/**
 * @file
 * \~english @brief Polled driver environment. Hardware hooks, registers and bounded waits.
 * \~korean  @brief 폴링 드라이버용 하드웨어 훅과 레지스터, 대기 시간 제한을 모은다.
 */
#ifndef KW_DRIVER_H
#define KW_DRIVER_H
#include <stddef.h>
#include <stdint.h>
#include <devicetree_generated.h>       /* KW_DT_*: the hardware of the board, from its devicetree
                                         * KW_DT_*는 devicetree에서 가져온 보드 하드웨어 정보다. */
#include <kw/kw_config.h>               /* KW_CFG_*: the software options / KW_CFG_*는 소프트웨어 옵션이다. */
#include <kw_soc.h>                     /* hook functions of the chip and of the board; the include path decides which
                                         * 칩과 보드의 훅 함수는 include 경로에 따라 결정된다. */
#include <kw_board.h>
#include <kw/reg.h>                     /* rd32() ... wr8(), ram_ptr(), TMO() / rd32()부터 wr8()까지와 ram_ptr(), TMO() */
#include <kw/drivers/clock.h>           /* kw_clock_init() / kw_clock_init() 선언 */
#include <kw/drivers/watchdog.h>        /* kw_wdt_feed(), for every loop that can wait; kw_wdt_arm()
                                         * 대기할 수 있는 모든 루프에서 쓰는 kw_wdt_feed()와 kw_wdt_arm() */

/**
 * \~english @brief soc_emmc_clock_on(): clock and block reset of the eMMC host; on DW MSHC also the phase of the drive clock.
 * \~korean  @brief soc_emmc_clock_on()은 eMMC 호스트의 클록과 블록 리셋을 처리한다.
 *           DW MSHC에서는 구동 클록 위상도 설정한다.
 */
#ifndef soc_emmc_clock_on
#define soc_emmc_clock_on()   ((void)0)
#endif
/**
 * \~english @brief soc_emmc_glue(): DWC_mshc only, after its reset: vendor area; card detect, where the SoC does not tie it.
 * \~korean  @brief soc_emmc_glue()는 DWC_mshc 리셋 후에만 쓴다.
 *           벤더 영역을 설정하고 SoC가 카드 감지 신호를 고정하지 않으면 이 신호도 처리한다.
 */
#ifndef soc_emmc_glue
#define soc_emmc_glue()       ((void)0)
#endif

/**
 * \~english @brief A function of one file that the host tests call directly too: a check behind another check is reached in no
 *           other way.
 * \~korean  @brief 한 파일 안에서만 쓰지만 호스트 테스트에서도 직접 호출하는 함수다.
 *           그래야만 앞선 검사에 가려진 다음 검사에 도달할 수 있다.
 */
#ifdef KW_HOST_TEST
#define KW_HOST_STATIC
#else
#define KW_HOST_STATIC static
#endif

void kw_delay_ms(uint32_t ms);                      /**<
     * \~english @brief at least ms milliseconds at the clock BL1 has set; serves the watchdog once per ms
     * \~korean  @brief BL1이 설정한 클록에서 최소 ms밀리초 동안 기다린다.
     *           1 ms마다 watchdog을 갱신한다.
     */
#endif
