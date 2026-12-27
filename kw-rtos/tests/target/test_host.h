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
 * For tests only: on a chip without a debugger the BKPT is a fault.
 * 테스트 펌웨어는 실행 프로그램에 문자와 실행 종료 코드를 전달한다. 호스트는 두 종류다. 이 트리의 시뮬레이터는 콘솔
 * 레지스터(kw_soc.h의 KW_SOC_CONSOLE_ADDR)가 있고 칩의 RAM을 직접 읽는다. QEMU는 세미호스팅(Arm IHI 0100, "Semihosting for
 * AArch32 and AArch64")으로 호스트가 BKPT 0xAB를 요청으로 처리하며 r0에 번호, r1에 인수를 둔다. QEMU가 끝나면 RAM을 볼 수
 * 없으므로 명령줄에 "save"를 주면(tests/emu/qemu/run_qemu.py) 데이터 RAM에서 사용한 부분과 CPU 레지스터 일부를 QEMU를 시작한
 * 디렉터리의 파일 두 개에 쓴다. "kw run"처럼 이 인수가 없으면 종료 코드가 0이 아닐 때만 코드를 출력한다. 디버거 없는 칩에서
 * BKPT는 폴트이므로 테스트에만 쓴다. */
#ifndef TEST_HOST_H
#define TEST_HOST_H

#include <stdint.h>
#include <kw/kw_arch.h>

extern uint8_t __kw_data_free_start[];          /* kw/linker.h hides it from an image with the system heap
                                                 * 시스템 힙이 있는 이미지에서는 kw/linker.h가 이를 숨긴다 */

#ifdef KW_SOC_CONSOLE_ADDR

/* One character of output. Any context.
 * 문자 하나를 출력한다. 모든 문맥에서 호출할 수 있다. */
static inline void test_putc(char c) { *(volatile uint32_t *)KW_SOC_CONSOLE_ADDR = (uint8_t)c; }

/* Ends the run with this code. Any context.
 * 이 코드로 실행을 끝낸다. 모든 문맥에서 호출할 수 있다. */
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
#define SEMIHOST_EXIT   0x20u           /* SYS_EXIT_EXTENDED / SYS_EXIT_EXTENDED 호출 */

static inline uint32_t semihost(uint32_t number, const volatile void *argument)
{
    register uint32_t r0 __asm("r0") = number;
    register const volatile void *r1 __asm("r1") = argument;

    __asm volatile("bkpt 0xAB" : "+r"(r0) : "r"(r1) : "memory", "cc");
    return r0;
}

/* One character of output. Any context.
 * 문자 하나를 출력한다. 모든 문맥에서 호출할 수 있다. */
static inline void test_putc(char c)
{
    semihost(SEMIHOST_WRITEC, &c);
}

static inline void test_save(const char *name, uint32_t length, uintptr_t from, uint32_t bytes)
{
    uint32_t block[3] = { (uint32_t)(uintptr_t)name, 5u, length };     /* 5: "wb" / 5는 "wb" 모드다 */
    uint32_t file = semihost(SEMIHOST_OPEN, block);

    block[0] = file;
    block[1] = (uint32_t)from;
    block[2] = bytes;
    semihost(SEMIHOST_WRITE, block);
    semihost(SEMIHOST_CLOSE, block);
}

/* Ends the run with this code; the files are "ram" and "end" (the words of `end` below). Any context.
 * 이 코드로 실행을 끝낸다. 파일은 "ram"과 "end"(아래 `end`의 워드들)다. 모든 문맥에서 호출할 수 있다. */
static inline void __attribute__((noreturn)) test_exit(uint32_t code)
{
    uint32_t end[8] = { code }, stop[2] = { 0x20026u, code != 0u };     /* ADP_Stopped_ApplicationExit
         * ADP_Stopped_ApplicationExit 코드 */
    char line[16] = "";
    uint32_t ask[2] = { (uint32_t)(uintptr_t)line, sizeof(line) }, i;

    __asm volatile("cpsid i\n mrs %0, msp\n mrs %1, psp\n mrs %2, control\n mrs %3, ipsr"
                   : "=r"(end[1]), "=r"(end[2]), "=r"(end[3]), "=r"(end[4]) : : "memory");
    end[5] = *(volatile uint32_t *)0xE000ED08u;                         /* VTOR / VTOR 레지스터 */
    end[6] = *(volatile uint32_t *)0xE000ED14u;                         /* CCR / CCR 레지스터 */
    end[7] = *(volatile uint32_t *)0xE000ED24u;                         /* SHCSR / SHCSR 레지스터 */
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

#endif /* KW_SOC_CONSOLE_ADDR / KW_SOC_CONSOLE_ADDR 주소 */

#endif /* TEST_HOST_H / TEST_HOST_H 끝 */
