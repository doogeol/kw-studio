/** Optional services for a product-owned bl1_main(share, magic). */
#ifndef KW_BL1_MAIN_H
#define KW_BL1_MAIN_H
#include <kw/boot_policy.h>

#ifdef KW_BOARD_HAS_MAIN
/* Standard hand-off preparation. Call once, before using storage or recovery.
 * 표준 인계를 쓸 때 공유 블록 검증, SoC 보정, 클록 설정과 요청 소비를 한 번 수행한다. */
void bl1_boot_prepare(uint32_t share, uint32_t magic);

/* For a product that supplies its own clocks or needs an earlier decision point:
 * attach validates the hand-off and consumes the watchdog hint without peripheral I/O.
 * 자체 클록을 쓰거나 하드웨어 초기화 전에 분기할 때는 아래 단계를 따로 사용한다. */
void bl1_boot_attach(uint32_t share, uint32_t magic);
void bl1_start_clock(void);

/* An attempt that starts a firmware never returns. A failed scan closes the medium.
 * 성공하면 제어권을 넘긴다. 실패하면 매체를 닫고 돌아온다. */
void bl1_scan_medium(uint32_t medium);
uint32_t bl1_try_recovery(void);  /* KW_RJ_NONE when unavailable */
void bl1_request_rom_recovery(void) __attribute__((noreturn));
#endif
#endif
