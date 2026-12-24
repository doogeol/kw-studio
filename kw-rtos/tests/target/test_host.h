/* What test firmware says to the program that runs it: characters, and the end of the run with a code. Two hosts:
 *
 * the simulator of this tree, whose console has registers (KW_SOC_CONSOLE_ADDR in kw_soc.h): it looks into the RAM of the
 * chip by itself;
 *
 * QEMU, by semihosting (Arm IHI 0100, "Semihosting for AArch32 and AArch64"): a BKPT 0xAB that the host takes as a
 * request, number in r0, argument in r1. Nobody can look into the RAM when QEMU has ended, so with the command line "save"
 * (tests/emu/qemu/run_qemu.py) the program writes the used part of its data RAM and some registers of the CPU into two
 * files of the directory in which QEMU was started. Without it, as with "kw run", it prints its code if that is not 0.
 *
 * For tests only: on a chip without a debugger the BKPT is a fault. */
#ifndef TEST_HOST_H
#define TEST_HOST_H

#include <stdint.h>
#include <kw/kw_arch.h>

extern uint8_t __kw_data_free_start[];          /* kw/linker.h hides it from an image with the system heap */

#ifdef KW_SOC_CONSOLE_ADDR

/* One character of output. Any context. */
static inline void test_putc(char c) { *(volatile uint32_t *)KW_SOC_CONSOLE_ADDR = (uint8_t)c; }

/* Ends the run with this code. Any context. */
static inline void __attribute__((noreturn)) test_exit(uint32_t code)
{
    *(volatile uint32_t *)(KW_SOC_CONSOLE_ADDR + 4) = code;
    for (;;) { }
}

#else

#define SEMIHOST_OPEN   0x01u
#define SEMIHOST_CLOSE  0x02u
#define SEMIHOST_WRITEC 0x03u
#define SEMIHOST_WRITE  0x05u
#define SEMIHOST_CMDLINE 0x15u
#define SEMIHOST_EXIT   0x20u           /* SYS_EXIT_EXTENDED */

static inline uint32_t semihost(uint32_t number, const volatile void *argument)
{
    register uint32_t r0 __asm("r0") = number;
    register const volatile void *r1 __asm("r1") = argument;

    __asm volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory", "cc");
    return r0;
}

/* One character of output. Any context. */
static inline void test_putc(char c)
{
    semihost(SEMIHOST_WRITEC, &c);
}

static inline void test_save(const char *name, uint32_t length, uintptr_t from, uint32_t bytes)
{
    uint32_t block[3] = { (uint32_t)(uintptr_t)name, 5u, length };     /* 5: "wb" */
    uint32_t file = semihost(SEMIHOST_OPEN, block);

    block[0] = file;
    block[1] = (uint32_t)from;
    block[2] = bytes;
    semihost(SEMIHOST_WRITE, block);
    semihost(SEMIHOST_CLOSE, block);
}

/* Ends the run with this code; the files are "ram" and "end" (the words of `end` below). Any context. */
static inline void __attribute__((noreturn)) test_exit(uint32_t code)
{
    uint32_t end[8] = { code }, stop[2] = { 0x20026u, code != 0u };     /* ADP_Stopped_ApplicationExit */
    char line[16] = "";
    uint32_t ask[2] = { (uint32_t)(uintptr_t)line, sizeof(line) }, i;

    __asm volatile("cpsid i\n mrs %0, msp\n mrs %1, psp\n mrs %2, control\n mrs %3, ipsr"
                   : "=r"(end[1]), "=r"(end[2]), "=r"(end[3]), "=r"(end[4]) : : "memory");
    end[5] = *(volatile uint32_t *)0xE000ED08u;                         /* VTOR */
    end[6] = *(volatile uint32_t *)0xE000ED14u;                         /* CCR */
    end[7] = *(volatile uint32_t *)0xE000ED24u;                         /* SHCSR */
    if (semihost(SEMIHOST_CMDLINE, ask) == 0u && line[0] == 's') {
        test_save("ram", 3, KW_DT_DATA_RAM_BASE, (uint32_t)((uintptr_t)__kw_data_free_start - KW_DT_DATA_RAM_BASE));
        test_save("end", 3, (uintptr_t)end, sizeof(end));
    } else if (code != 0u) {
        for (i = 32; i != 0u; i -= 4u)
            test_putc("0123456789ABCDEF"[(code >> (i - 4u)) & 0xFu]);
        test_putc('\n');
    }
    semihost(SEMIHOST_EXIT, stop);
    for (;;) { }
}

#endif /* KW_SOC_CONSOLE_ADDR */

#endif /* TEST_HOST_H */
