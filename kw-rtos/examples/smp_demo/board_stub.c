/* Board glue TEMPLATE for a multi-core Cortex-M3 SoC.
 *
 * Everything marked TODO depends on your SoC and must be replaced: the
 * register addresses below are placeholders, not a real device. */
#include <stdint.h>
#include <string.h>
#include "kw/kw.h"
#include "kw_board.h"

/* TODO: replace with your SoC's registers. */
#define SOC_CORE_ID_REG   (*(volatile uint32_t *)0x40000000u) /* reads own core index */
#define SOC_IPI_SET_REG   (*(volatile uint32_t *)0x40000004u) /* write 1<<core to raise */
#define SOC_IPI_CLR_REG   (*(volatile uint32_t *)0x40000008u) /* write 1<<core to clear */
#define SOC_CORE_RUN_REG  (*(volatile uint32_t *)0x4000000Cu) /* write 1<<core to release */
#define SOC_IPI_IRQn      0u                                  /* NVIC line of the IPI */

#define NVIC_ISER0 (*(volatile uint32_t *)0xE000E100u)

uint32_t kw_board_core_id(void)
{
    return SOC_CORE_ID_REG;
}

void kw_board_ipi_send(uint32_t core)
{
    SOC_IPI_SET_REG = 1u << core;
}

/* IPI interrupt handler: runs on the target core. */
void IPI_Handler(void);
void IPI_Handler(void)
{
    SOC_IPI_CLR_REG = 1u << kw_board_core_id();
    kw_ipi_isr();
}

/* Each core has its own NVIC: enable the IPI line on the calling core. */
static void board_core_init(void)
{
    NVIC_ISER0 = 1u << SOC_IPI_IRQn;
}

void board_init(void);
void board_init(void)
{
    board_core_init();
}

void board_start_secondary_cores(void);
void board_start_secondary_cores(void)
{
    uint32_t c;
    for (c = 1; c < KW_CFG_NUM_CORES; c++)
        SOC_CORE_RUN_REG = 1u << c;     /* TODO: your core release sequence */
}

/* ---- startup ----------------------------------------------------------- */
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
extern uint32_t _core_stack_size;
int main(void);
void secondary_main(void);
void PendSV_Handler(void);
void HardFault_Handler(void);
void MemManage_Handler(void);
void BusFault_Handler(void);
void UsageFault_Handler(void);
void SysTick_Handler(void);
void Reset_Handler(void);

static void Default_Handler(void)
{
    for (;;) { }
}

/* Every core resets here on the shared image. Each takes its own handler
 * stack, carved downwards from _estack. */
__attribute__((naked)) void Reset_Handler(void)
{
    __asm volatile(
        "ldr  r0, =0x40000000        \n"   /* TODO: SOC_CORE_ID_REG */
        "ldr  r0, [r0]               \n"
        "ldr  r1, =_core_stack_size  \n"
        "mul  r1, r0, r1             \n"
        "ldr  r2, =_estack           \n"
        "subs r2, r2, r1             \n"
        "msr  msp, r2                \n"
        "bl   board_reset_c          \n"
        "b    .                      \n");
}

void board_reset_c(uint32_t core);
void board_reset_c(uint32_t core)
{
    if (core == 0) {
        memcpy(&_sdata, &_sidata, (size_t)((char *)&_edata - (char *)&_sdata));
        memset(&_sbss, 0, (size_t)((char *)&_ebss - (char *)&_sbss));
        main();
    } else {
        board_core_init();
        secondary_main();
    }
    for (;;) { }
}

__attribute__((section(".isr_vector"), used))
static void (*const vectors[])(void) = {
    (void (*)(void))(uintptr_t)&_estack,
    Reset_Handler,
    Default_Handler,            /* NMI */
    HardFault_Handler,          /* fault handlers come from the port */
    MemManage_Handler,
    BusFault_Handler,
    UsageFault_Handler,
    0, 0, 0, 0,
    Default_Handler,            /* SVCall */
    Default_Handler,            /* DebugMon */
    0,
    PendSV_Handler,
    SysTick_Handler,
    IPI_Handler,                /* IRQ0: TODO match SOC_IPI_IRQn */
};

/* Minimal libc pieces so the demo links with -nostartfiles/-ffreestanding. */
void *memcpy(void *d, const void *s, size_t n)
{
    char *dd = d;
    const char *ss = s;
    while (n--)
        *dd++ = *ss++;
    return d;
}

void *memset(void *d, int c, size_t n)
{
    char *dd = d;
    while (n--)
        *dd++ = (char)c;
    return d;
}
