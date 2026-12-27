/**
 * @file
 * \~english @brief kw-rom: what differs between CPU architectures and is C: RV32.
 *           DRAFT, never compiled.
 * \~korean  @brief kw-rom에서 CPU 아키텍처에 따라 달라지는 C 코드 중 RV32용이다.
 *           아직 컴파일한 적 없는 초안이다.
 */
#ifndef KW_ARCH_H
#define KW_ARCH_H
#include <kw_soc.h>

/**
 * \~english @brief kw_arch_reset(): asks for a reset of the whole system.
 *           It may return: the caller waits for the reset. A RISC-V core has no such request of its own.
 * \~korean  @brief kw_arch_reset()은 시스템 전체 리셋을 요청한다.
 *           반환할 수 있으므로 호출자가 리셋을 기다린다. RISC-V 코어 자체에는 이런 요청 기능이 없다.
 */
#ifndef soc_reset
#error "a RISC-V SoC names its reset request: soc_reset() in kw_soc.h"
#endif
#define kw_arch_reset() soc_reset()
#endif
