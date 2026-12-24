/* Host tests: main program. usage: <program> T1 T6 ... : runs these tests in this process, prints one line for each
 * with the number of its cases. Exit code 0 only if every case passed and no test was empty.
 *
 * Every program contains all tests; which of them mean something for its chip, board and hooks is decided in
 * CMakeLists.txt, where the programs are listed. */
#include "harness.h"
#include "tests.h"
#include <stdarg.h>
#include <stdio.h>
#include <sys/resource.h>

#define CPU_SECONDS 60                  /* against an endless loop without any register access; CPU time, not the clock */
#define MAX_SHOWN 20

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
};

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
/* A finding ends the program at once with its addresses. Looking up the names starts another program, which has hung on
 * some machines; ASAN_OPTIONS=symbolize=1 switches it on by hand. */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{
    return "symbolize=0";
}
#endif
#endif

static char label[160];
static uint32_t cases, failed, case_failed;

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
    if (failed > MAX_SHOWN)
        return;
    printf("  FAILED [%s] ", label);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
}

int main(int argc, char **argv)
{
    struct rlimit cpu = { CPU_SECONDS, CPU_SECONDS };
    uint32_t bad = 0;
    size_t t;
    int a;

    setrlimit(RLIMIT_CPU, &cpu);
    setvbuf(stdout, 0, _IOLBF, 0);
    for (a = 1; a < argc; a++) {
        for (t = 0; t < COUNT(tests) && strcmp(tests[t].name, argv[a]); t++)
            ;
        if (t == COUNT(tests)) {
            printf("no test \"%s\"\n", argv[a]);
            return 1;
        }
        cases = failed = ram_checked = 0;
        world_new();
        tests[t].run();
        if (!cases)
            printf("  FAILED [%s] no case: this program is not built for this test\n", argv[a]);
        if (!cases || failed)
            bad++;
        printf("%-3s %-28s %5u cases, %u failed; RAM compared after %u starts\n", tests[t].name, tests[t].title, cases,
               failed, ram_checked);
    }
    if (argc < 2)
        printf("usage: %s T1 T2 ...\n", argv[0]);
    return argc < 2 || bad;
}
