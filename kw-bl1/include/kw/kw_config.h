/**
 * @file
 * \~english @brief kw-bl1: the software options of BL1 with their defaults.
 *           A board sets the ones it wants otherwise in KW_BOARD_CONFIG of its board.cmake (NAME=VALUE); a derived board inherits
 *           them. Numbers only: tests/emu/config.in and scripts/imgargs.in include this file too, and cmake/kw_chain.cmake
 *           refuses an option that has no line "#define KW_CFG_..." here. Facts about the hardware are no options: they are in
 *           the devicetree.
 * \~korean  @brief kw-bl1의 소프트웨어 옵션과 기본값이다.
 *           보드는 board.cmake의 KW_BOARD_CONFIG에 바꿀 값만 NAME=VALUE로 넣고 파생 보드는 이를 상속한다. tests/emu/config.in과
 *           scripts/imgargs.in도 이 파일을 포함하므로 숫자만 쓴다. cmake/kw_chain.cmake는 여기에 "#define KW_CFG_..." 줄이 없는
 *           옵션을 거부한다. 하드웨어 정보는 devicetree에 둔다.
 */
#ifndef KW_CONFIG_H
#define KW_CONFIG_H

#ifndef KW_CFG_BL1_VERSION              /**
 * \~english @brief the version field of this BL1's image header
 * \~korean  @brief 이 BL1 이미지 헤더의 버전 필드
 */
#define KW_CFG_BL1_VERSION       1
#endif
#ifndef KW_CFG_BL1_TRIALS               /**
 * \~english @brief starts of a firmware on trial, 1..4
 * \~korean  @brief 펌웨어 시험 시작 횟수(1..4)
 */
#define KW_CFG_BL1_TRIALS        1
#endif
#ifndef KW_CFG_BL1_TRIAL_WDT_S          /**
 * \~english @brief watchdog seconds of a trial start when the request names none, 0 = none
 * \~korean  @brief 요청에 시간이 없을 때 시험 시작에 쓸 watchdog 시간(초).
 *           0이면 사용하지 않는다.
 */
#define KW_CFG_BL1_TRIAL_WDT_S   0
#endif
#ifndef KW_CFG_BL1_ROUNDS               /**
 * \~english @brief fruitless rounds before a BL1 without stream asks the ROM for its recovery
 * \~korean  @brief 스트림이 없는 BL1이 ROM에 복구를 요청하기 전까지 실패를 허용하는 라운드 수
 */
#define KW_CFG_BL1_ROUNDS        3
#endif
#ifndef KW_CFG_BL1_EMMC_RELIABLE        /**
 * \~english @brief 1 = state block by reliable write when the device takes CMD23
 * \~korean  @brief 1이면 CMD23을 받는 장치에서 상태 블록을 reliable write로 쓴다.
 */
#define KW_CFG_BL1_EMMC_RELIABLE 1
#endif
#ifndef KW_CFG_BL1_SIG_REQUIRED         /**
 * \~english @brief 1 = refuse a firmware without signature block; needs bl1_sig_check()
 * \~korean  @brief 1이면 서명 블록이 없는 펌웨어를 거부한다.
 *           bl1_sig_check()가 필요하다.
 */
#define KW_CFG_BL1_SIG_REQUIRED  0
#endif
#endif
