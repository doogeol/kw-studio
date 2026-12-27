/**
 * @file
 * \~english @brief kw-bl1, RISC-V: DRAFT, never compiled.
 *           What the C code needs from the architecture. kw/bl1.h includes this file behind <kw_soc.h>.
 * \~korean  @brief kw-bl1, RISC-V 초안으로 아직 컴파일한 적이 없다.
 *           C 코드가 쓰는 아키텍처 인터페이스다. kw/bl1.h에서 <kw_soc.h> 다음에 이 파일을 포함한다.
 */
#ifndef KW_ARCH_H
#define KW_ARCH_H
#include <kw/reg.h>

/**
 * \~english @brief kw_arch_reset(): asks for a reset of the whole system; the caller waits for it in an endless loop.
 *           RISC-V has no register for it that BL1 could know, so every chip names soc_reset() in its kw_soc.h. The request to
 *           the ROM (contract 5.3) was written to RAM just before: soc_reset() begins with a fence.
 * \~korean  @brief kw_arch_reset()은 시스템 전체 리셋을 요청한다.
 *           호출자는 무한 루프에서 리셋을 기다린다. RISC-V에는 BL1이 공통으로 쓸 리셋 레지스터가 없어 칩마다 kw_soc.h에
 *           soc_reset()을 지정한다. 직전에 RAM에 ROM 요청(계약 5.3)을 썼으므로 soc_reset()은 fence로 시작한다.
 */
#if defined KW_HOST_TEST
void host_reset(void) __attribute__((noreturn));        /**<
     * \~english @brief records the request, leaves by longjmp
     * \~korean  @brief 요청을 기록하고 longjmp로 빠져나간다.
     */
#define kw_arch_reset() host_reset()
#elif defined soc_reset
#define kw_arch_reset() soc_reset()
#else
#error "a RISC-V chip names its reset request: soc_reset() in kw_soc.h"
#endif
#endif
