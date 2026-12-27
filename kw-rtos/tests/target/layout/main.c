/* Checks from inside what arch/common/image.ld.in and the start contract promise. Each failed check sets a
 * bit of the exit code. The test (tests/emu/run_layout.py) fills RAM with 0xA5 before the start.
 * arch/common/image.ld.in과 시동 규약이 보장하는 사항을 내부에서 확인한다. 검사 실패마다 종료 코드의 비트 하나를 설정한다.
 * 테스트(tests/emu/run_layout.py)는 시작 전 RAM을 0xA5로 채운다. */
#include <string.h>
#include <kw/kw_arch.h>
#include <kw/boot_share.h>
#include "../test_host.h"

/* Size of the block at the base of data RAM, by the text of the boot contract and not by the header.
 * 헤더 대신 부트 규약의 설명을 기준으로 한 데이터 RAM 시작점의 블록 크기. */
#define BOOT_SHARE_SIZE ((48u + 12u * (KW_DT_NUM_CPUS - 1u) + 7u) & ~7u)

static KW_ARCH_SHARED_DATA volatile uint32_t shared_word;
static volatile uint32_t initialised = 0x12345678u;
static volatile uint8_t cleared[64];
static volatile uint32_t untouched KW_NOINIT;
static const char text[] = "layout ok\n";

/* An address as a number that the compiler knows nothing about: it takes two symbols for two different places.
 * 컴파일러가 서로 다른 심볼을 서로 다른 위치로 간주하므로 컴파일러가 출처를 알 수 없는 숫자로 주소를 다룬다. */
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
#if KW_CFG_VECTOR_MODE == KW_VECTOR_RELAY       /* the relay word belongs to the start code / 릴레이 워드는 시동 코드 몫이다 */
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
    /* Free data RAM goes to the end, or to the crash record in front of the area that every start overwrites.
     * 빈 데이터 RAM은 끝까지 이어지거나 매 시동마다 덮어쓰는 영역 앞의 크래시 기록까지 이어진다. */
    bad |= (at(__kw_data_top_end) != KW_DT_DATA_RAM_BASE + KW_DT_DATA_RAM_SIZE) << 8;
#if KW_CFG_CRASH_RECORD
    bad |= (at(__kw_data_top_start) != at(__kw_data_top_end) - 4096u) << 8;
    bad |= (at(__kw_data_free_end) != at(__kw_data_top_start) - KW_CFG_CRASH_SIZE) << 8;
#else
    bad |= (at(__kw_data_top_start) != at(__kw_data_top_end) || at(__kw_data_free_end) != at(__kw_data_top_end)) << 8;
#endif
    bad |= ((uintptr_t)__kw_code_free_end != KW_DT_CODE_RAM_BASE + KW_DT_CODE_RAM_SIZE) << 9;
    /* Free memory starts behind everything in use, and at most 7 bytes later.
     * 빈 메모리는 사용 중인 모든 영역이 끝난 뒤 최대 7바이트 이내에서 시작한다. */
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
    if (initialised)                                        /* always; the compiler does not know it
                                                             * 항상 그렇지만 컴파일러는 모른다 */
        test_exit(bad);
    kw_kernel_start();                                      /* not reached: refers to the kernel
                                                             * 도달하지 않는 코드로 커널을 참조한다 */
    return 0;
}
