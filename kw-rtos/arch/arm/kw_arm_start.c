/* Start code and vector table of an ARMv7-M image, for arch/common/image.ld.in.
 *
 * It belongs to component arch and serves every image kind, so a boot image must not need the kernel for it:
 * there every exception stops the core. A firmware image names the handlers of component arch_kernel.
 *
 * Stand-in until step F4: a core that the image has no handler stack for (number KW_CFG_NUM_CORES or above) is
 * not parked. The SoC must keep such a core in reset. */
#include <string.h>
#include "kw/linker.h"
#include <kw_soc.h>
#if defined(KW_IMAGE_FIRMWARE)
#include "kw/kw.h"
#endif

#if !defined(__ARM_ARCH_7M__) && !defined(__ARM_ARCH_7EM__)
#error "kw_arm_start.c is for ARMv7-M: an image for another CPU brings its own kw_reset, without component arch"
#endif

#define SCB_VTOR (*(volatile uint32_t *)0xE000ED08u)

/* Handler stack of every core: core c uses the bytes from its top, kw_arch_hstack[c] + KW_CFG_HANDLER_STACK_SIZE,
 * downwards. The linker script checks the size of the array. */
KW_USED __attribute__((section(".kw_hstack"), aligned(8)))
uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE];

int main(void);                         /* core 0, .data and .bss ready; does not return */
void kw_reset(void);
void kw_arm_start(uint32_t core);

/* Hook of the SoC, on core 0 before main(): .data and .bss are ready, the vectors are installed. */
void kw_soc_early_init(void);
__attribute__((weak)) void kw_soc_early_init(void) { }

static void kw_arm_stop(void)
{
    for (;;) { }
}

/* Entry of the image, from reset or from the image that ran before. There is no stack yet: the number of the
 * calling core selects one. ARMv6-M instructions only: tests/target/start runs this file on scripts/kwemu. */
__attribute__((naked)) void kw_reset(void)
{
    __asm volatile(
        ".syntax unified             \n"
        "ldr  r0, =%c0               \n"
        "ldr  r0, [r0]               \n"        /* r0 = core, also the argument of kw_arm_start() */
        "adds r1, r0, #1             \n"
        "ldr  r2, =%c1               \n"
        "muls r1, r2, r1             \n"
        "ldr  r2, =kw_arch_hstack    \n"
        "adds r1, r1, r2             \n"
        "msr  msp, r1                \n"
        "bl   kw_arm_start           \n"
        "b    .                      \n"
        ".ltorg                      \n" : : "i"(KW_SOC_CORE_ID_ADDR), "i"(KW_CFG_HANDLER_STACK_SIZE));
}

#if defined(KW_IMAGE_FIRMWARE) && KW_CFG_NUM_CORES > 1
/* What a secondary core does after its start; an application may define its own. */
void secondary_main(void);
__attribute__((weak)) void secondary_main(void) { kw_kernel_start(); }
#endif

KW_USED void kw_arm_start(uint32_t core)
{
    if (core == 0) {                    /* before another core runs this image */
        memcpy(__kw_data_start, __kw_data_load, (size_t)((char *)__kw_data_end - (char *)__kw_data_start));
        memset(__kw_bss_start, 0, (size_t)((char *)__kw_bss_end - (char *)__kw_bss_start));
        memset(__kw_shared_start, 0, (size_t)((char *)__kw_shared_end - (char *)__kw_shared_start));
    }
    SCB_VTOR = (uint32_t)(uintptr_t)__kw_image_start;           /* every core has its own */
    __asm volatile("dsb" : : : "memory");
    if (core == 0) {
        kw_soc_early_init();
        main();
    }
#if defined(KW_IMAGE_FIRMWARE) && KW_CFG_NUM_CORES > 1
    else {
        kw_soc_core_init();
        secondary_main();
    }
#endif
    for (;;) { }
}

#if defined(KW_IMAGE_FIRMWARE)
void HardFault_Handler(void);           /* arch/arm/kw_arm_port.c */
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void PendSV_Handler(void);
void SysTick_Handler(void);
#endif

KW_USED __attribute__((section(".kw_vectors")))
static void (*const vectors[])(void) = {
    (void (*)(void))(uintptr_t)(kw_arch_hstack[0] + KW_CFG_HANDLER_STACK_SIZE),
    kw_reset,
#if defined(KW_IMAGE_FIRMWARE)
    kw_arm_stop,                        /* NMI */
    HardFault_Handler,
    MemManage_Handler,
    BusFault_Handler,
    UsageFault_Handler,
    0, 0, 0, 0,
    kw_arm_stop,                        /* SVCall */
    kw_arm_stop,                        /* DebugMon */
    0,
    PendSV_Handler,
    SysTick_Handler,
#if KW_SOC_IPI_LINE != 0
#error "this table has one interrupt line: the inter-processor interrupt on line 0"
#endif
    kw_soc_ipi_isr,
#else
    [2 ... 15] = kw_arm_stop,           /* a boot image polls: no handler, and no interrupt line enabled */
#endif
};
