/**
 * @file
 * \~english @brief Polled driver environment. Hardware hooks and bounded waits are available from reset.
 * \~korean  @brief 리셋 직후 쓸 수 있는 하드웨어 훅과 대기 시간 제한을 모은 폴링 드라이버 헤더다.
 */
#ifndef KW_DRIVER_H
#define KW_DRIVER_H
#include <stddef.h>
#include <stdint.h>
#include <devicetree_generated.h>       /* numbers of SoC and board, KW_DT_*: scripts/kwdtgen.py
                                         * SoC와 보드의 수치 KW_DT_*는 scripts/kwdtgen.py에서 만든다. */
#include <kw_levels.h>                  /* comments: a new file of SoC or board builds this again: cmake/kw_dts.cmake
                                         * 주석을 참고한다. SoC나 보드 파일이 새로 생기면 cmake/kw_dts.cmake가 다시 빌드한다. */
#include <kw_soc.h>                     /* hook functions; the include path decides which files these are: cmake/kw_chain.cmake
                                         * 훅 함수의 파일은 include 경로가 정한다(cmake/kw_chain.cmake). */
#include <kw_board.h>
#include <kw/reg.h>
#include <kw/drivers/watchdog.h>        /* every loop that can wait longer than 1 ms calls kw_wdt_feed()
                                         * 1 ms 넘게 기다릴 수 있는 모든 루프가 kw_wdt_feed()를 호출한다. */

/* Expose internal functions and state to the test harness only.
 * 시험할 때만 내부 함수와 상태를 하네스에서 직접 볼 수 있다. */
#ifdef KW_HOST_TEST
#define KW_HOST_STATIC
#else
#define KW_HOST_STATIC static
#endif

#ifndef soc_emmc_clock_on
#define soc_emmc_clock_on()    ((void)0)
#endif
#ifndef soc_emmc_glue
#define soc_emmc_glue()        ((void)0)
#endif

/**
 * \~english @brief Waits at least ms milliseconds at the reset clock and at most twice as long (KW_DT_LOOP_CYCLES); serves the
 *           watchdog once per millisecond.
 * \~korean  @brief 리셋 클록에서 최소 ms밀리초, 최대 그 두 배만큼 기다린다(KW_DT_LOOP_CYCLES).
 *           1 ms마다 watchdog을 갱신한다.
 */
void kw_delay_ms(uint32_t ms);
#endif
