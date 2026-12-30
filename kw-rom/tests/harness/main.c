/* Host tests: main program. usage: <program> T1 [n] T6 [n] ... : runs these tests in this process, prints one line for each
 * with the number of its cases. Exit code 0 only if every case passed and no test was empty or had fewer than n cases:
 * a loop that ends too early must not look like success.
 *
 * Every program contains all tests; which of them mean something for its chip, board and hooks is decided in
 * CMakeLists.txt, where the programs are listed.
 * 호스트 테스트의 주 프로그램이다. <program> T1 [n] T6 [n] ... 형식으로 실행하면 이 프로세스에서 지정한 테스트를 수행하고
 * 테스트별로 사례 수를 한 줄씩 출력한다. 모든 사례가 통과하고 비어 있거나 사례 수가 n보다 적은 테스트가 없을 때만 종료 코드가
 * 0이다. 루프가 너무 일찍 끝나도 성공처럼 보이면 안 된다. 모든 프로그램에 전체 테스트가 들어 있다. 칩, 보드, 훅별로 의미 있는
 * 테스트는 프로그램이 나열된 CMakeLists.txt에서 정한다. */
#include "harness.h"
#include "tests.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef __arm__
#include <sys/resource.h>
#endif

#define CPU_SECONDS 60                  /* against an endless loop without any register access; CPU time, not the clock
                                         * 레지스터에 접근하지 않는 무한 루프에 대비해 실제 경과 시간 대신 CPU 시간을 쓴다 */
#define MAX_SHOWN 20                    /* cases that say why they failed / 실패 이유를 알리는 사례 */
#define MAX_LINES 200                   /* of messages in all: a check inside a poll loop could print for a minute
                                         * 전체 메시지 수다. 폴링 루프 안의 검사는 1분 동안 출력할 수도 있다. */

static const struct test { const char *name, *title; void (*run)(void); } tests[] = {
    { "T1", "vectors of the contract", test_vectors },
    { "T2", "selection", test_select },
    { "T3", "limits of the header checks", test_limits },
    { "T4", "paths of a start", test_paths },
    { "T5", "request", test_request },
    { "T6", "eMMC", test_emmc },
    { "T7", "SPI NOR", test_nor },
    { "T8", "order of the media", test_order },
    { "T9", "RAM", test_ram },
    { "T10", "watchdog", test_watchdog },
    { "T11", "hooks of the image checks", test_hooks },
    { "T12", "guards, each one alone", test_guards },
    { "T13", "guards, nothing gets through", test_nothing_through },
    { "T14", "device identity", test_devices },
    { "T15", "storage lifecycle", test_lifecycle },
};

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
/* A finding ends the program at once with its addresses. Looking up the names starts another program, which has hung on
 * some machines; ASAN_OPTIONS=symbolize=1 switches it on by hand.
 * 문제가 발견되면 주소를 표시하고 프로그램을 즉시 끝낸다. 이름 조회 시 다른 프로그램이 시작되는데 일부 컴퓨터에서 멈춘 적이
 * 있다. ASAN_OPTIONS=symbolize=1로 직접 켤 수 있다. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "symbolize=0";
}
#endif
#endif

static char label[160];
static uint32_t cases, failed, case_failed, lines;

void t_case(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(label, sizeof(label), fmt, ap);
    va_end(ap);
    cases++;
    case_failed = 0;
}

void t_fail(const char *fmt, ...)
{
    va_list ap;

    if (!case_failed)
        failed++;
    case_failed = 1;
    if (failed > MAX_SHOWN || ++lines > MAX_LINES)
        return;
    printf("  FAILED [%s] ", label);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

int main(int argc, char **argv)
{
    uint32_t bad = 0, least;
    size_t t;
    int a;

#ifndef __arm__                          /* tests/qemu: ctest ends a program that hangs
                                          * tests/qemu에서 프로그램이 멈추면 ctest가 종료한다 */
    setrlimit(RLIMIT_CPU, &(struct rlimit){ CPU_SECONDS, CPU_SECONDS });
#endif
    setvbuf(stdout, 0, _IOLBF, 0);
    for (a = 1; a < argc; a++) {
        for (t = 0; t < COUNT(tests) && strcmp(tests[t].name, argv[a]); t++)
            ;
        if (t == COUNT(tests)) {
            printf("no test \"%s\"\n", argv[a]);
            return 1;
        }
        cases = failed = lines = ram_checked = forbidden_accesses = 0;
        world_new();
        tests[t].run();
        if (!cases)
            printf("  FAILED [%s] no case: this program is not built for this test\n", argv[a]);
        least = a + 1 < argc && argv[a + 1][0] >= '0' && argv[a + 1][0] <= '9' ? (uint32_t)strtoul(argv[++a], 0, 10) : 1;
        if (cases && cases < least)
            printf("  FAILED [%s] %u cases, but it had %u: tests/check-inventory.tsv\n", tests[t].name, cases, least);
        if (cases < least || failed)
            bad++;
        printf("%-3s %-28s %5u cases, %u failed; RAM compared after %u starts\n", tests[t].name, tests[t].title, cases,
               failed, ram_checked);
        if (forbidden_accesses)
            printf("%-3s %u forbidden accesses\n", tests[t].name, forbidden_accesses);
    }
    if (argc < 2)
        printf("usage: %s T1 [least number of cases] T2 ...\n", argv[0]);
    return argc < 2 || bad;
}
