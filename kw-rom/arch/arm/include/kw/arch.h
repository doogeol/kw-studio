/**
 * @file
 * \~english @brief kw-rom: what differs between CPU architectures and is C: Cortex-M.
 * \~korean  @brief kw-rom에서 CPU 아키텍처에 따라 달라지는 C 코드 중 Cortex-M용이다.
 */
#ifndef KW_ARCH_H
#define KW_ARCH_H
#include <kw/reg.h>

/**
 * \~english @brief kw_arch_reset(): asks for a reset of the whole system.
 *           It may return: the caller waits for the reset.
 * \~korean  @brief kw_arch_reset()은 시스템 전체 리셋을 요청한다.
 *           함수가 반환할 수 있으므로 호출자가 리셋을 기다린다.
 */
#ifdef KW_HOST_TEST
void host_reset(void) __attribute__((noreturn));        /**<
     * \~english @brief tests/harness/bus.c: records the request, leaves by longjmp
     * \~korean  @brief tests/harness/bus.c에서 요청을 기록하고 longjmp로 빠져나간다.
     */
#define kw_arch_reset() host_reset()
#else
static inline void kw_arch_reset(void)
{
    __asm volatile ("dsb" : : : "memory");      /**<
         * \~english @brief first the failure signal of the board must have reached its device
         * \~korean  @brief 먼저 보드의 실패 신호가 해당 장치에 도달해야 한다.
         */
    wr32(0xE000ED0Cu, 0x05FA0004u);     /**<
         * \~english @brief AIRCR = VECTKEY | SYSRESETREQ
         * \~korean  @brief AIRCR에 VECTKEY | SYSRESETREQ를 쓴다.
         */
}
#endif
#endif
