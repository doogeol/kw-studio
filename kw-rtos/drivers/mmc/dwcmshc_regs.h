/* Synopsys DWC_mshc: registers of the SD Host Controller standard at their natural widths, and the two of the vendor area
 * that the driver uses. The width of a register is the width of its access: a wider read-modify-write would clear status bits
 * (0x30), launch a command again (0x0C) or write a neighbour.
 * Synopsys DWC_mshc의 SD Host Controller 표준 레지스터를 본래 폭으로 정의하고 드라이버가 쓰는 벤더 영역 레지스터 두 개도
 * 정의한다. 레지스터 폭에 맞춰 접근해야 한다. 더 넓게 읽고 수정해 쓰면 상태 비트가 지워지거나(0x30) 명령을 다시
 * 실행하거나(0x0C) 이웃 레지스터에 쓰게 된다. */
#ifndef DRV_DWCMSHC_REGS_H
#define DRV_DWCMSHC_REGS_H

#include <kw/reg.h>

#define SDH_BLKSZ       0x04u           /* 16: block size / 16비트 블록 크기 */
#define SDH_BLKCNT      0x06u           /* 16: block count / 16비트 블록 수 */
#define SDH_ARG         0x08u           /* 32: argument / 32비트 인수 */
#define SDH_XFER_CMD    0x0Cu           /* 32: transfer mode | command << 16; the write of its last byte launches
                                         * 32비트. 전송 모드 | 명령 << 16이며 마지막 바이트를 쓰면 명령이 시작된다. */
#define SDH_TM_DMA          0x0001u     /* transfer mode: DMA enable / 전송 모드에서 DMA 사용 */
#define SDH_TM_BCE          0x0002u     /* block count enable / 블록 수 사용 */
#define SDH_TM_READ         0x0010u     /* card to host / 카드에서 호스트로 전송 */
#define SDH_TM_MULTI        0x0020u     /* multiple blocks / 여러 블록 */
#define SDH_CMD_RSP_136     0x0001u     /* command: response type / 명령의 응답 유형 */
#define SDH_CMD_RSP_48      0x0002u
#define SDH_CMD_CRC         0x0008u     /* check the CRC of the response / 응답의 CRC 검사 */
#define SDH_CMD_INDEX       0x0010u     /* check the index in the response / 응답의 인덱스 검사 */
#define SDH_CMD_DATA        0x0020u     /* a data phase follows / 데이터 단계가 이어진다. */
#define SDH_RESP(n)     (0x10u + 4u * (n))      /* 32: response, bits R[39:8], or R[127:8] over all four
                                                 * 32비트 응답. R[39:8] 또는 네 레지스터에 걸친 R[127:8]이다. */
#define SDH_BUF         0x20u           /* 32: buffer data port / 32비트 버퍼 데이터 포트 */
#define SDH_PSTATE      0x24u           /* 32: present state / 32비트 현재 상태 */
#define SDH_PS_INHIBIT_CMD  KW_BIT(0)
#define SDH_PS_INHIBIT_DAT  KW_BIT(1)
#define SDH_PS_DAT0         KW_BIT(20)  /* level of DAT0 / DAT0의 레벨 */
#define SDH_HC1         0x28u           /* 8: host control 1 / 8비트 호스트 제어 1 */
#define SDH_HC1_4BIT        0x02u
#define SDH_HC1_HS          0x04u
#define SDH_HC1_ADMA2       0x10u       /* DMA select: ADMA2 with 32-bit addresses / DMA 선택값은 32비트 주소를 쓰는 ADMA2다. */
#define SDH_HC1_8BIT        0x20u
#define SDH_HC1_CD_TEST     0xC0u       /* the test level "inserted" replaces the card-detect pin
                                         * 카드 감지 핀 대신 테스트 레벨 "삽입됨"을 쓴다. */
#define SDH_PWR         0x29u           /* 8: power control / 8비트 전원 제어 */
#define SDH_PWR_ON          0x01u
#define SDH_CLK         0x2Cu           /* 16: clock control; divider bits 7:0 in 15:8, 9:8 in 7:6
                                         * 16비트 클록 제어. 분주값 비트 7:0은 15:8에, 9:8은 7:6에 둔다. */
#define SDH_CLK_INT_EN      0x0001u
#define SDH_CLK_STABLE      0x0002u
#define SDH_CLK_SD_EN       0x0004u
#define SDH_CLK_PLL_EN      0x0008u
#define SDH_CLK_DIV_MAX     0x3FFu
#define SDH_TOUT        0x2Eu           /* 8: data time-out, 2^(13 + n) periods of TMCLK
                                         * 8비트 데이터 타임아웃. TMCLK의 2^(13 + n)주기다. */
#define SDH_TOUT_MAX        0x0Eu
#define SDH_SWRST       0x2Fu           /* 8: software reset, a bit reads 1 until the reset is done
                                         * 8비트 소프트웨어 리셋. 리셋이 끝날 때까지 해당 비트가 1로 읽힌다. */
#define SDH_RST_ALL         0x01u
#define SDH_RST_CMD         0x02u
#define SDH_RST_DAT         0x04u
#define SDH_NIS         0x30u           /* 16: normal interrupt status, write 1 to clear
                                         * 16비트 정상 인터럽트 상태. 1을 쓰면 지워진다. */
#define SDH_NIS_CMD         0x0001u     /* command complete / 명령 완료 */
#define SDH_NIS_XFER        0x0002u     /* transfer complete / 전송 완료 */
#define SDH_NIS_WR_READY    0x0010u     /* the buffer takes a block / 버퍼가 한 블록을 받을 수 있다. */
#define SDH_NIS_RD_READY    0x0020u     /* the buffer holds a block / 버퍼에 한 블록이 들어 있다. */
#define SDH_NIS_ERR         0x8000u     /* read-only: a bit of EIS is set / 읽기 전용. EIS의 비트가 하나 이상 켜져 있다. */
#define SDH_NIS_ALL         0x7FFFu
#define SDH_EIS         0x32u           /* 16: error interrupt status, write 1 to clear
                                         * 16비트 오류 인터럽트 상태. 1을 쓰면 지워진다. */
#define SDH_EIS_CMD_TOUT    0x0001u
#define SDH_EIS_CMD_CRC     0x0002u
#define SDH_EIS_CMD_BAD     0x000Cu     /* end bit, index / 끝 비트와 인덱스 */
#define SDH_EIS_CMD_GROUP   0x000Fu
#define SDH_EIS_DAT_TOUT    0x0010u
#define SDH_EIS_DAT_CRC     0x0020u
#define SDH_EIS_DAT_END     0x0040u
#define SDH_EIS_DAT_GROUP   0x0070u
#define SDH_EIS_ADMA        0x0200u
#define SDH_EIS_ALL         0xFFFFu
#define SDH_NIE         0x34u           /* 16: status enables: without its bit an event does not reach NIS or EIS
                                         * 16비트 상태 활성화. 해당 비트가 꺼져 있으면 이벤트가 NIS나 EIS에 도달하지 않는다. */
#define SDH_EIE         0x36u
#define SDH_NSIG        0x38u           /* 16: signal enables: status bits that drive the interrupt line
                                         * 16비트 신호 활성화. 인터럽트 선을 구동할 상태 비트를 정한다. */
#define SDH_ESIG        0x3Au
#define SDH_NIE_PIO         0x0033u     /* what a request listens to, for both kinds of enables
                                         * 요청에서 감시할 이벤트. 두 종류의 활성화 설정에 모두 쓴다. */
#define SDH_NIE_DMA         0x0003u
#define SDH_EIE_ALL         0x027Fu
#define SDH_EIE_WRITE       (SDH_EIE_ALL & ~SDH_EIS_DAT_TOUT)
#define SDH_HC2         0x3Eu           /* 16: host control 2 / 16비트 호스트 제어 2 */
#define SDH_HC2_MODE        0x0007u     /* for eMMC: 0 legacy, 1 high speed SDR / eMMC에서 0은 레거시, 1은 고속 SDR이다. */
#define SDH_HC2_MODE_HS     0x0001u
#define SDH_CAPS        0x40u           /* 32: capabilities, low word / 32비트 기능 정보의 하위 워드 */
#define SDH_CAP_ADMA2       KW_BIT(19)
#define SDH_ADMA_ADDR   0x58u           /* 32: descriptor table / 32비트 디스크립터 표 */
#define SDH_VENDOR_PTR  0xE8u           /* 16: offset of the vendor area in bits 11:0
                                         * 16비트 레지스터의 비트 11:0에 벤더 영역 오프셋이 있다. */
#define SDH_VERSION     0xFEu           /* 16 / 16비트 */

/* Vendor area.
 * 벤더 영역 */
#define SDH_V_EMMC_CTRL 0x2Cu           /* 16 / 16비트 */
#define SDH_V_EMMC_CARD_IS_EMMC 0x0001u
#define SDH_V_EMMC_RST_N        0x0004u /* level of the reset pin / 리셋 핀의 레벨 */
#define SDH_V_EMMC_RST_N_OE     0x0008u /* the pin is driven / 핀을 구동한다. */

/* A line of an ADMA2 table: two words, attributes | bytes << 16 and the bus address.
 * ADMA2 표의 한 행은 두 워드다. 첫 워드는 속성 | 바이트 수 << 16이고 둘째는 버스 주소다. */
#define SDH_ADMA_LINE   0x21u           /* transfer data, valid / 데이터 전송, 유효함 */
#define SDH_ADMA_END    0x02u

#endif /* DRV_DWCMSHC_REGS_H / DRV_DWCMSHC_REGS_H 헤더 가드 끝 */
