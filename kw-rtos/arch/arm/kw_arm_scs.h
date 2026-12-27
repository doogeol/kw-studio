/* kw-rtos, Cortex-M: registers of the system control space used by arch/arm. Per core. Word
 * accesses only (ARMv6-M has no others). [v7] = absent on ARMv6-M.
 * kw-rtos Cortex-M의 arch/arm에서 쓰는 코어별 시스템 제어 공간 레지스터다. 워드 단위로만 접근한다(ARMv6-M은 다른 접근이 없다).
 * [v7]은 ARMv6-M에 없다는 뜻이다. */
#ifndef KW_ARM_SCS_H
#define KW_ARM_SCS_H
#include <stdint.h>
#define KW_SCS(addr) (*(volatile uint32_t *)(addr))
#define SYST_CSR    KW_SCS(0xE000E010u)
#define SYST_RVR    KW_SCS(0xE000E014u)
#define SYST_CVR    KW_SCS(0xE000E018u)
#define NVIC_ISER   (&KW_SCS(0xE000E100u))
#define NVIC_ICER   (&KW_SCS(0xE000E180u))
#define NVIC_ISPR   (&KW_SCS(0xE000E200u))
#define NVIC_IPR    (&KW_SCS(0xE000E400u))
#define SCB_CCR     KW_SCS(0xE000ED14u)
#define SCB_SHPR3   KW_SCS(0xE000ED20u)
#define SCB_SHCSR   KW_SCS(0xE000ED24u)     /* [v7] / [v7] 전용 */
#define SCB_CFSR    KW_SCS(0xE000ED28u)     /* [v7] / [v7] 전용 */
#define SCB_HFSR    KW_SCS(0xE000ED2Cu)     /* [v7] / [v7] 전용 */
#define SCB_MMFAR   KW_SCS(0xE000ED34u)     /* [v7] / [v7] 전용 */
#define SCB_BFAR    KW_SCS(0xE000ED38u)     /* [v7] / [v7] 전용 */
#define SCB_CCSIDR  KW_SCS(0xE000ED80u)     /* M7 / M7용 */
#define SCB_CSSELR  KW_SCS(0xE000ED84u)     /* M7 / M7용 */
#define SCB_CPACR   KW_SCS(0xE000ED88u)     /* M4F, M7 / M4F, M7용 */
#define MPU_TYPE    KW_SCS(0xE000ED90u)     /* M0+, [v7] / M0+, [v7]용 */
#define MPU_CTRL    KW_SCS(0xE000ED94u)
#define MPU_RNR     KW_SCS(0xE000ED98u)
#define MPU_RBAR    KW_SCS(0xE000ED9Cu)
#define MPU_RASR    KW_SCS(0xE000EDA0u)
#define DEMCR       KW_SCS(0xE000EDFCu)     /* [v7] / [v7] 전용 */
#define SCB_FPCCR   KW_SCS(0xE000EF34u)     /* M4F, M7 / M4F, M7용 */
#define SCB_ICIALLU KW_SCS(0xE000EF50u)     /* M7 / M7용 */
#define SCB_ICIMVAU KW_SCS(0xE000EF58u)     /* M7 / M7용 */
#define SCB_DCIMVAC KW_SCS(0xE000EF5Cu)     /* M7 / M7용 */
#define SCB_DCISW   KW_SCS(0xE000EF60u)     /* M7 / M7용 */
#define SCB_DCCMVAU KW_SCS(0xE000EF64u)     /* M7 / M7용 */
#define SCB_DCCMVAC KW_SCS(0xE000EF68u)     /* M7 / M7용 */
#define SCB_DCCSW   KW_SCS(0xE000EF6Cu)     /* M7 / M7용 */
#define DWT_CTRL    KW_SCS(0xE0001000u)     /* [v7] / [v7] 전용 */
#define kw_arm_dsb() __asm volatile("dsb sy" : : : "memory")
#define kw_arm_isb() __asm volatile("isb" : : : "memory")
#endif
