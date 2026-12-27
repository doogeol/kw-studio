/**
 * @file
 * \~english @brief kw-rtos: the clock hook of a board.
 *           It needs neither a clock device nor the driver model: the reset code calls it before any device exists.
 * \~korean  @brief kw-rtos 보드의 클록 훅이다.
 *           장치가 생기기 전에 리셋 코드가 호출하므로 클록 장치나 드라이버 모델이 필요 없다.
 */
#ifndef KW_CLOCK_HOOK_H
#define KW_CLOCK_HOOK_H

#include <kw/kw_config.h>
#include <kw/kw_err.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Brings oscillators, PLLs and clock tree to the state that the devicetree of the board describes, with the CPU
 *           at KW_CFG_CPU_HZ.
 *           A board that has such a function sets KW_CFG_BOARD_CLOCK_INIT=1 in its board.cmake and defines it; on every other
 *           board the call is this empty function and the firmware runs with the clocks it finds.
 *
 *           The firmware calls it at EVERY start, whatever an earlier stage says about the clocks: one that has set the same CPU
 *           clock may have set other peripheral clocks, and wrong baud rates would come without a message. So the hook begins by
 *           selecting a clock source that is safe in every state, works from the reset state as well as from any tree that a
 *           loader has left, and may run again when the work is already done.
 *
 *           KW_OK or a negative code; at start a failure ends in kw_fatal_hook(6). Boot, core 0, interrupts masked, after
 *           kw_soc_early_init() and before main().
 * \~korean  @brief 발진기, PLL과 클록 트리를 보드의 devicetree에 맞게 설정하고 CPU는 KW_CFG_CPU_HZ로 맞춘다.
 *           이 함수가 있는 보드는 board.cmake에 KW_CFG_BOARD_CLOCK_INIT=1을 설정하고 함수를 정의한다. 다른 보드는 빈 함수를
 *           호출하고 펌웨어는 기존 클록으로 실행된다. 앞 단계가 클록에 대해 뭐라고 알렸든 펌웨어는 시작할 때마다 호출한다. CPU
 *           클록이 같아도 주변 장치 클록이 다르면 아무 경고 없이 통신 속도가 틀릴 수 있다. 따라서 훅은 어느 상태에서나 안전한
 *           클록 소스를 먼저 선택한다. 리셋 직후와 로더가 남긴 어떤 트리에서도 동작해야 하며 이미 설정을 마친 뒤에도 다시 실행할
 *           수 있어야 한다. KW_OK 또는 음수 코드를 반환한다. 시작 시 실패하면 kw_fatal_hook(6)으로 끝난다. 부팅 중 코어 0에서
 *           인터럽트를 막고 kw_soc_early_init() 뒤, main() 전에 호출한다.
 */
#if KW_CFG_BOARD_CLOCK_INIT
int kw_board_clock_init(void);
#else
static inline int kw_board_clock_init(void) { return KW_OK; }
#endif

#ifdef __cplusplus
}
#endif
#endif /* KW_CLOCK_HOOK_H / KW_CLOCK_HOOK_H 끝 */
