/* arch/arm/kw_arm_start.c, the start code of ARMv7-M images, compiled for the simulated ARMv6-M cores, and what it
 * needs from the port, the chip and the application. */
#include "kw/linker.h"
#include <kw_soc.h>
#if defined(KW_IMAGE_FIRMWARE)
#include "kw/kw.h"
#endif

KW_ARCH_SHARED_DATA uint32_t shared_word;       /* read by ../layout/main.c */

#if defined(KW_IMAGE_FIRMWARE)
#undef  KW_SOC_IPI_LINE
#define KW_SOC_IPI_LINE 0                       /* the only line of that vector table; nothing raises it here */

void kw_soc_core_init(void);
void kw_soc_core_init(void) { }
void kw_kernel_start(void) { for (;;) { } }     /* from secondary_main(), the default of the start code */

#define HANDLER(name) void name(void); void name(void) { for (;;) { } }
HANDLER(HardFault_Handler)
HANDLER(MemManage_Handler)
HANDLER(BusFault_Handler)
HANDLER(UsageFault_Handler)
HANDLER(PendSV_Handler)
HANDLER(SysTick_Handler)
HANDLER(kw_soc_ipi_isr)
#endif

/* Read behind the kernel headers, which still see the real CPU. */
#define __ARM_ARCH_7M__ 1
#include "../../../arch/arm/kw_arm_start.c"
