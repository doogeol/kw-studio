/* Host tests: main program. usage: <program> T1 [n] T6 [n] ... : runs these tests in this process, prints one line for each
 * with the number of its cases. Exit code 0 only if every case passed and no test was empty or had fewer than n cases:
 * a loop that ends too early must not look like success.
 *
 * Every program contains all tests; which of them mean something for its chip, board and hooks is decided in
 * CMakeLists.txt, where the programs are listed. */
#include "harness.h"
#include "tests.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#ifndef __arm__
#include <sys/resource.h>
#endif

#define CPU_SECONDS 60                  /* against an endless loop without any register access; CPU time, not the clock */
#define MAX_SHOWN 20                    /* cases that say why they failed */
#define MAX_LINES 200                   /* of messages in all: a check inside a poll loop could print for a minute */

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

#ifndef __arm__                          /* tests/qemu: ctest ends a program that hangs */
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
