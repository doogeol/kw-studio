/* Is the system control space really private?  Every core writes its own pattern to every writable system register,
 * waits until all the others have done the same, and reads its registers back. */
#include <stdint.h>

#define REG(address) (*(volatile uint32_t *)(address))
#define NCORES REG(0x40001004)
#define MAXCORES 4
enum { LIST = 24 };

static const uint32_t registers[] = {
    0xE000E014,                                                         /* SYST_RVR */
    0xE000E100, 0xE000E200,                                             /* NVIC_ISER, NVIC_ISPR */
    0xE000E400, 0xE000E404, 0xE000E408, 0xE000E40C, 0xE000E410, 0xE000E414, 0xE000E418, 0xE000E41C,
    0xE000ED08, 0xE000ED10, 0xE000ED1C, 0xE000ED20,                     /* VTOR, SCR, SHPR2, SHPR3 */
    0xE000ED98, 0xE000ED9C, 0xE000EDA0,                                 /* MPU_RNR, RBAR, RASR */
};
#define COUNT (sizeof registers / sizeof registers[0])

volatile uint32_t written[MAXCORES][LIST], seen[MAXCORES][LIST], ready[MAXCORES], done[MAXCORES];
volatile uint32_t special[MAXCORES][3];

static uint32_t pattern(uint32_t core, uint32_t i)
{
    switch (registers[i]) {
    case 0xE000E014: return 0x111111 * (core + 1);
    case 0xE000E100: return 0x01000000u << core;                        /* enabled, never pending */
    case 0xE000E200: return 0x00010000u << core;                        /* pending, never enabled */
    case 0xE000ED08: return 0x100 * (core + 1);
    case 0xE000ED10: return core << 1 & 6;
    case 0xE000ED1C: return (core & 3) << 30;
    case 0xE000ED20: return (core & 3) << 30 | (~core & 3) << 22;
    case 0xE000ED98: return core + 1;
    case 0xE000ED9C: return 0x20000000 + 0x1000 * core;                 /* base of the region chosen by RNR */
    case 0xE000EDA0: return 0x03000017 + (core << 1);
    default:         return 0x40404040 * (core & 3) ^ (i & 1 ? 0xC0004000 : 0x00C08000);
    }
}

static void meet(volatile uint32_t *flags, uint32_t core)
{
    flags[core] = 1;
    for (uint32_t i = 0; i < NCORES; i++)
        while (!flags[i])
            ;
}

void smp_main(uint32_t core)
{
    uint32_t psp = 0x20003000 + 0x40 * core, primask = core & 1, value;
    __asm__ volatile ("cpsid i\n msr psp, %0" :: "r" (psp));
    for (uint32_t i = 0; i < COUNT; i++) {
        written[core][i] = pattern(core, i);
        REG(registers[i]) = written[core][i];
    }
    if (!primask)
        __asm__ volatile ("cpsie i");
    meet(ready, core);
    for (uint32_t i = 0; i < COUNT; i++)
        seen[core][i] = REG(registers[i]);
    __asm__ volatile ("mrs %0, psp" : "=r" (value));
    special[core][0] = value - psp;
    __asm__ volatile ("mrs %0, primask" : "=r" (value));
    special[core][1] = value ^ primask;
    special[core][2] = REG(0xE000ED04) & 0x1FF;                         /* VECTACTIVE: thread mode */
    meet(done, core);
    if (core == 0)
        REG(0x40000004) = 0;
    for (;;)
        ;
}
