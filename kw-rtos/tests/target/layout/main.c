/* Checks from inside what arch/common/image.ld.in and the start contract promise. Each failed check sets a
 * bit of the exit code. The test (tests/emu/run_layout.py) fills RAM with 0xA5 before the start. */
#include <string.h>
#include "kw/linker.h"
#include <kw_soc.h>

#define REG(addr) (*(volatile uint32_t *)(addr))

/* Size of the block that all images share, as arch/common/image.ld.in lays it out. */
#define BOOT_SHARE_SIZE ((48u + 12u * (KW_DT_NUM_CPUS - 1u) + 7u) & ~7u)

/* The start code: start.S, or that of the architecture (tests/target/start). */
extern uint8_t kw_arch_hstack[KW_CFG_NUM_CORES][KW_CFG_HANDLER_STACK_SIZE];
extern uint32_t shared_word;
static volatile uint32_t initialised = 0x12345678u;
static volatile uint8_t cleared[64];
static volatile uint32_t untouched KW_NOINIT;
static const char text[] = "layout ok\n";

/* An address as a number that the compiler knows nothing about: it takes two symbols for two different places. */
static uintptr_t at(const volatile void *p)
{
    uintptr_t v = (uintptr_t)p;
    __asm volatile("" : "+r"(v));
    return v;
}

int main(void);
int main(void)
{
    uint32_t bad = 0, i;
    volatile uint8_t local[8];
    uintptr_t sp = (uintptr_t)local;

    bad |= (initialised != 0x12345678u) << 0;
    for (i = 0; i < sizeof(cleared); i++)
        bad |= (cleared[i] != 0) << 1;
    bad |= (sp < (uintptr_t)kw_arch_hstack[0] || sp >= (uintptr_t)(kw_arch_hstack[0] + KW_CFG_HANDLER_STACK_SIZE)) << 2;
    bad |= (untouched != 0xA5A5A5A5u) << 3;
    for (i = 0; i < BOOT_SHARE_SIZE; i += 4)
        bad |= (*(volatile uint32_t *)(KW_DT_DATA_RAM_BASE + i) != 0xA5A5A5A5u) << 4;
    bad |= ((uintptr_t)kw_arch_hstack != KW_DT_DATA_RAM_BASE + BOOT_SHARE_SIZE) << 5;
    bad |= (shared_word != 0) << 6;
    bad |= (strlen(text) != 10) << 7;
    bad |= ((uintptr_t)__kw_data_free_end != KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE) << 8;
#if defined(KW_IMAGE_FIRMWARE)
    bad |= ((uintptr_t)__kw_code_free_end != KW_DT_CODE_RAM_BASE + KW_DT_CODE_RAM_SIZE) << 9;
#else
    bad |= (at(__kw_code_free_end) != at(__kw_code_free_start)) << 9;
#endif
    /* Free memory starts behind everything in use, and at most 7 bytes later. */
    bad |= (at(__kw_code_free_start) != ((at(__kw_image_end) + 7u) & ~7u)) << 10;
#ifdef KW_DT_SHARED_RAM_BASE
    bad |= (at(__kw_data_free_start) != ((at(&untouched + 1) + 7u) & ~7u)) << 11;
#else
    bad |= (at(__kw_data_free_start) != at(__kw_shared_end)) << 11;
    bad |= (at(__kw_shared_start) < at(&untouched + 1)) << 12;
#endif
    bad |= (at(&shared_word) < at(__kw_shared_start) || at(&shared_word) >= at(__kw_shared_end)) << 13;
    for (i = 0; !bad && text[i]; i++)
        REG(KW_SOC_CONSOLE_ADDR) = (uint8_t)text[i];
    REG(KW_SOC_CONSOLE_ADDR + 4u) = bad;                    /* ends the run */
    return 0;
}
