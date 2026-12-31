/** @file Services for a board supplying its own rom_main() via KW_BOARD_MAIN.
 * 보드가 리셋 직후 실행하는 rom_main()을 직접 정의할 때 사용하는 선택적 서비스다. */
#ifndef KW_ROM_MAIN_H
#define KW_ROM_MAIN_H
#include <kw/boot_policy.h>

#ifdef KW_BOARD_HAS_MAIN
/* Call once after soc_early_init() when using the KW hand-off. This initializes
 * SHARE and consumes the one-shot request. It performs no media or UART I/O.
 * 표준 인계 정보를 쓰면 SoC 초기화 뒤 한 번만 호출한다. 일회성 요청도 여기서 소비한다. */
void rom_boot_prepare(void);

/* One storage attempt, using the board policy or the standard KIMG search.
 * A failed attempt closes the medium. The recovery stream is not a storage medium.
 * 저장 매체 하나를 검사한다. 실패하면 닫고 돌아온다. UART는 받지 않는다. */
void rom_scan_medium(uint32_t medium);

/* One standard UART recovery attempt. Rechecks the SoC permission on every call.
 * Returns KW_RJ_NONE if unavailable, otherwise the rejection code. Success never returns.
 * 복구 허용 여부를 매번 확인한다. 사용 불가 시 KW_RJ_NONE, 실패 시 거부 코드를 반환한다. */
uint32_t rom_try_recovery(void);

/* Same UART protocol, but accept firmware KIMG only. A BL1 gets KW_RJ_TYPE. */
uint32_t rom_try_fw_recovery(void);
#endif
#endif
