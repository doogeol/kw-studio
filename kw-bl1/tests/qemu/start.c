/* Tests on QEMU: vector table and start. The start code of newlib is not used: it asks QEMU where the stack is, and the answer
 * differs from board to board. QEMU loads the ELF file into RAM and clears what has no content, so nothing is copied here.
 * QEMU 테스트의 벡터 테이블과 시작 코드다. newlib의 시작 코드는 QEMU에 스택 위치를 묻는데 답이 보드마다 달라 쓰지 않는다.
 * QEMU가 ELF 파일을 RAM에 로드하고 내용이 없는 곳을 지우므로 여기서 복사할 것은 없다. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

extern char stack_top[];                /* qemu.ld / qemu.ld에서 제공 */
int main(int argc, char **argv);
void initialise_monitor_handles(void);  /* newlib, semihosting: opens stdin, stdout and stderr
                                         * newlib의 세미호스팅에서 stdin, stdout, stderr를 연다 */

static uint32_t semihosting(uint32_t operation, const void *parameter)
{
    register uint32_t r0 __asm__("r0") = operation;
    register const void *r1 __asm__("r1") = parameter;

    __asm__ volatile ("bkpt 0xAB" : "+r" (r0) : "r" (r1) : "memory");
    return r0;
}

/* No exception is expected: QEMU ends with exit code 1.
 * 예외는 예상하지 않는다. 발생하면 QEMU가 종료 코드 1로 끝난다. */
static void fault(void)
{
    semihosting(0x18, (const void *)0x20023);           /* SYS_EXIT, ADP_Stopped_RunTimeErrorUnknown
                                                         * SYS_EXIT와 ADP_Stopped_RunTimeErrorUnknown */
    for (;;)
        ;
}

void reset(void);
void reset(void)
{
    static char line[256], *argv[17];
    struct { char *text; uint32_t size; } block = { line, sizeof(line) };
    int argc = 0;
    char *word;

    initialise_monitor_handles();
    if (semihosting(0x15, &block))      /* SYS_GET_CMDLINE / SYS_GET_CMDLINE 호출 */
        fault();
    for (word = strtok(line, " "); word && argc < 16; word = strtok(0, " "))
        argv[argc++] = word;
    exit(main(argc, argv));
}

__attribute__((section(".vectors"), used)) static void (*const vectors[16])(void) = {
    (void (*)(void))stack_top, reset, fault, fault, fault, fault, fault, fault,
    fault, fault, fault, fault, fault, fault, fault, fault
};
