/* Checks from inside what arch/common/image.ld.in and the start contract promise. Each failed check sets a
 * bit of the exit code. The test (tests/emu/run_layout.py) fills RAM with 0xA5 before the start. */
#include <string.h>
#include <kw/kw_arch.h>
#include <kw/boot_share.h>
#include "../test_host.h"

/* Size of the block at the base of data RAM, by the text of the boot contract and not by the header. */
#define BOOT_SHARE_SIZE ((48u + 12u * (KW_DT_NUM_CPUS - 1u) + 7u) & ~7u)

static KW_ARCH_SHARED_DATA volatile uint32_t shared_word;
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
#if KW_CFG_VECTOR_MODE == KW_VECTOR_RELAY       /* the relay word belongs to the start code */
    bad |= (KW_BOOT_SHARE->vectors != (uint32_t)(uintptr_t)__kw_image_start) << 14;
    i = 4;
#else
    i = 0;
#endif
    for (; i < BOOT_SHARE_SIZE; i += 4)
        bad |= (*(volatile uint32_t *)(KW_DT_DATA_RAM_BASE + i) != 0xA5A5A5A5u) << 4;
    bad |= ((uintptr_t)kw_arch_hstack != KW_DT_DATA_RAM_BASE + BOOT_SHARE_SIZE || sizeof(struct kw_boot_share) > BOOT_SHARE_SIZE) << 5;
    bad |= (shared_word != 0) << 6;
    bad |= (strlen(text) != 10) << 7;
    /* Free data RAM goes to the end, or to the crash record in front of the area that every start overwrites. */
    bad |= (at(__kw_data_top_end) != KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE) << 8;
#if KW_CFG_CRASH_RECORD
    bad |= (at(__kw_data_top_start) != at(__kw_data_top_end) - 4096u) << 8;
    bad |= (at(__kw_data_free_end) != at(__kw_data_top_start) - KW_CFG_CRASH_SIZE) << 8;
#else
    bad |= (at(__kw_data_top_start) != at(__kw_data_top_end) || at(__kw_data_free_end) != at(__kw_data_top_end)) << 8;
#endif
    bad |= ((uintptr_t)__kw_code_free_end != KW_DT_CODE_RAM_BASE + KW_DT_CODE_RAM_SIZE) << 9;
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
        test_putc(text[i]);
    if (initialised)                                        /* always; the compiler does not know it */
        test_exit(bad);
    kw_kernel_start();                                      /* not reached: refers to the kernel */
    return 0;
}
