/* The library of the firmware as ARMv7-M code: string functions, number conversions, formatter. Without a kernel, from
 * main(). An access across a word border is a fault here (CCR.UNALIGN_TRP), although these CPUs could do it: the functions
 * are made for ARMv6-M, where it always is one.
 * 펌웨어 라이브러리의 문자열 함수, 숫자 변환, 형식 변환기를 ARMv7-M 코드로 시험한다. 커널 없이 main()에서 실행한다. 이 CPU는
 * 워드 경계를 넘는 접근이 가능하지만 여기서는 폴트로 처리한다(CCR.UNALIGN_TRP). 함수의 대상인 ARMv6-M에서는 항상 폴트이기
 * 때문이다. */
#include <stdarg.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "../kernel/test_image.h"
#include <kw/fmt.h>

#define LONGEST 80u
#define CCR     (*(volatile uint32_t *)0xE000ED14u)

/* The runner reads these.
 * 실행기가 이 값들을 읽는다. */
KW_USED volatile uint32_t failed_at, copies, texts, numbers;

static uint8_t mem[256] __attribute__((aligned(4))), want[256];

FATAL_ENDS_THE_RUN

static void bad(uint32_t line)
{
    failed_at = line;
    finish(line);
}
#define MUST(c) do { if (!(c)) bad(__LINE__); } while (0)

static void fill(uint32_t seed)
{
    uint32_t i;

    for (i = 0; i < sizeof(mem); i++)
        mem[i] = want[i] = (uint8_t)(i * 7u + seed);
}

static void compare(void)                       /* the whole memory: also what lies around the target
                                                 * 대상 주변을 포함한 메모리 전체 */
{
    uint32_t i;

    for (i = 0; i < sizeof(mem); i++)
        MUST(mem[i] == want[i]);
    copies++;
}

static void check_memory(void)
{
    uint32_t n, to, from, i;

    for (n = 0; n <= LONGEST; n++)
        for (to = 0; to < 4u; to++) {
            for (from = 0; from < 4u; from++) {
                fill(n);
                for (i = 0; i < n; i++)
                    want[8u + to + i] = mem[128u + from + i];
                MUST(memcpy(mem + 8u + to, mem + 128u + from, n) == mem + 8u + to);
                compare();
            }
            fill(n);
            for (i = 0; i < n; i++)
                want[8u + to + i] = 0xE7;
            MUST(memset(mem + 8u + to, 0x1E7, n) == mem + 8u + to);
            compare();
        }
    for (n = 0; n <= LONGEST; n += 3u)          /* every overlap, up and down / 양방향의 모든 겹침 */
        for (to = 20; to < 52u; to++) {
            fill(n);
            for (i = 0; i < n; i++)
                want[to + i] = mem[36u + i];
            MUST(memmove(mem + to, mem + 36, n) == mem + to);
            compare();
        }
    MUST(memcmp("abcd", "abce", 4) < 0 && memcmp("abcd", "abcd", 4) == 0 && memcmp("\x80", "\x01", 1) > 0);
    MUST(strlen("") == 0 && strlen("firmware") == 8 && strnlen("firmware", 3) == 3 && strcmp("a", "b") < 0);
    MUST(strncmp("abx", "aby", 2) == 0 && strchr("kw-rtos", '-')[1] == 'r' && strrchr("a/b/c", '/')[1] == 'c');
    MUST(memchr("abc", 'c', 2) == NULL && strspn("aabc", "ab") == 3 && strcspn("aabc", "c") == 3);
}

static uint32_t format(char *out, uint32_t size, const char *text, ...)
{
    struct kw_fmt_out o = { .buf = out, .cap = (uint16_t)(size - 1u) };
    va_list ap;
    int n;

    va_start(ap, text);
    n = kw_vfmt(&o, text, ap);
    va_end(ap);
    out[o.len] = 0;
    return (uint32_t)n;
}

#define TEXT(expected, ...) do { \
        char t[100]; \
        MUST(format(t, sizeof(t), __VA_ARGS__) == sizeof(expected) - 1u && strcmp(t, expected) == 0); \
        texts++; \
    } while (0)

static void check_formatter(void)
{
    TEXT("12345", "%d", 12345);
    TEXT("-2147483648 4294967295", "%d %u", (int)0x80000000u, 0xFFFFFFFFu);
    TEXT("thread 42 0000beef running", "%s %u %08x %s", "thread", 42u, 0xBEEFu, "running");
    TEXT("[3|y|  -42|7    |00ab|z|%]", "[%d|%s|%5d|%-5u|%04x|%c|%%]", 3, "y", -42, 7u, 0xABu, 'z');
    TEXT("-0042 ab 20001234", "%05d %.*s %p", -42, 2, "abc", (void *)0x20001234);
    TEXT("(null) abc|", "%s %.3s|", (char *)NULL, "abcdef");
    TEXT("1 %q %d", "%d %q %d", 1, 2);
#if KW_CFG_FMT_LL       /* a 64-bit argument starts at an even word: r2 and r3, or the stack behind a hole
                         * 64비트 인수는 짝수 번째 워드인 r2와 r3 또는 스택에서 한 칸 건너뛴 위치부터 시작한다 */
    TEXT("1 -9223372036854775808 7", "%d %lld %u", 1, (long long)0x8000000000000000ull, 7u);
    TEXT("18446744073709551615 123456789ABCDEF0 5", "%llu %llX %d", ~0ull, 0x123456789ABCDEF0ull, 5);
#endif
}

static void number(const char *text, int base, long value, uint32_t used)
{
    char *end;

    MUST(strtol(text, &end, base) == value && end == text + used);
    numbers++;
}

static void check_numbers(void)
{
    static const char over[] = "2147483648";
    char *end;

    number("  -12x", 10, -12, 5);
    number("0x7fffffffz", 0, 0x7FFFFFFF, 10);
    number("0x", 0, 0, 1);
    number("0755", 0, 0755, 4);
    number("zz", 36, 35 * 36 + 35, 2);
    number("-2147483648", 10, (long)0x80000000u, 11);
    number(over, 10, 0x7FFFFFFF, 10);
    number("+", 10, 0, 0);
    MUST(strtoul("4294967295", &end, 10) == 0xFFFFFFFFul && *end == 0);
    MUST(strtoul("4294967296", &end, 10) == 0xFFFFFFFFul && *end == 0);
    MUST(strtoul("-1", &end, 10) == 0xFFFFFFFFul && atoi(" 77 ") == 77);
}

int main(void)
{
    CCR |= 1u << 3;
    check_memory();
    check_formatter();
    check_numbers();
    if (copies)                                 /* always; the compiler does not know it / 항상 그렇지만 컴파일러는 모른다 */
        finish(0);
    kw_kernel_start();                          /* not reached: refers to the kernel / 도달하지 않는 코드로 커널을 참조한다 */
    return 0;
}
