/**
 * @file
 * \~english @brief kw-bl1, Cortex-M: what the C code needs from the architecture.
 *           kw/bl1.h includes this file behind <kw_soc.h>.
 * \~korean  @brief kw-bl1, Cortex-M의 C 코드가 쓰는 아키텍처 인터페이스다.
 *           kw/bl1.h에서 <kw_soc.h> 다음에 이 파일을 포함한다.
 */
#ifndef KW_ARCH_H
#define KW_ARCH_H
#include <kw/reg.h>

/**
 * \~english @brief kw_arch_reset(): asks for a reset of the whole system; the caller waits for it in an endless loop.
 *           The request to the ROM (contract 5.3) was written to RAM just before: a CPU with a store buffer has to empty it
 *           first, hence the barrier. A chip where AIRCR does not reset the whole system names soc_reset() in its kw_soc.h.
 * \~korean  @brief kw_arch_reset()은 시스템 전체 리셋을 요청한다.
 *           호출자는 무한 루프에서 리셋을 기다린다. 직전에 RAM에 ROM 요청(계약 5.3)을 썼으므로 저장 버퍼가 있는 CPU는 먼저
 *           배리어로 버퍼를 비워야 한다. AIRCR로 시스템 전체를 리셋할 수 없는 칩은 kw_soc.h에 soc_reset()을 지정한다.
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
#define kw_arch_reset() do { \
        __asm__ volatile ("dsb" : : : "memory"); \
        wr32(0xE000ED0Cu, 0x05FA0004u);     /**<
             * \~english @brief AIRCR = VECTKEY | SYSRESETREQ
             * \~korean  @brief AIRCR에 VECTKEY | SYSRESETREQ를 쓴다.
             */ \
    } while (0)
#endif
#endif
