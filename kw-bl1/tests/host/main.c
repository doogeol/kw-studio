/* kw-bl1 host tests: runs the tests named on the command line (T1 .. T14), or all that this build has, and prints
 * one line each with the number of cases. */
#include <stdarg.h>
#include <stdio.h>
#include <sys/resource.h>
#include "host.h"

struct t_opt t_opt;
uint32_t t_sig_required;
static uint32_t cases, failures;
static char label[200];

/* The shipped configurations have constants where these tests need variables, and no test hooks. */
#ifdef T_SHIPPED
#define SWEEP(fn) 0
#else
#define SWEEP(fn) fn
#endif

static const struct { const char *name, *title; void (*fn)(void); } tests[] = {
    { "T1", "vectors of the contract", t1_vectors },
    { "T2", "selection", t2_selection },
    { "T3", "order of a trial start", t3_order },
    { "T4", "power cut", t4_power_cut },
    { "T5", "mark fails", t5_mark_fails },
    { "T6", "limits", t6_limits },
    { "T7", "information block", SWEEP(t7_info) },
    { "T8", "fix-ups", t8_fixups },
    { "T9", "eMMC", SWEEP(t9_emmc) },
    { "T10", "SPI NOR", t10_nor },
    { "T11", "RAM", t11_ram },
    { "T12", "stream", SWEEP(t12_stream) },
    { "T13", "return to the ROM", t13_return },
    { "T14", "watchdog", SWEEP(t14_watchdog) },
};

void t_case(const char *fmt, ...)
{
    va_list ap;

    cases++;
    va_start(ap, fmt);
    vsnprintf(label, sizeof(label), fmt, ap);
    va_end(ap);
}

void t_fail(const char *fmt, ...)
{
    va_list ap;

    if (failures++ >= 12)
        return;
    printf("  FAILED [%s] ", label);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    printf("\n");
    fflush(stdout);
}

void opt_default(void)
{
#ifdef T_SHIPPED
    t_opt = (struct t_opt){ KW_BL1_EMMC, KW_BL1_NOR, KW_BL1_STREAM, KW_BL1_TRIALS, KW_BL1_TRIAL_WDT_S, KW_BL1_ROUNDS,
                            KW_BL1_EMMC_RELIABLE, KW_BL1_VERSION, KW_BOARD_ID, board_medium(), KW_CHIP_CODE_BASE,
                            0, 0, 0, 0, 0, 0 };
#else                                   /* the options of the reference board */
    t_opt = (struct t_opt){ .emmc = 1, .nor = 1, .trials = 1, .rounds = 3, .reliable = 1, .version = 1, .board_id = 1,
                            .board_medium = 1, .code_base = 0x10000000 };
    t_sig_required = 0;
#endif
    memset(&emmc_k, 0, sizeof(emmc_k));
    memset(&nor_k, 0, sizeof(nor_k));
    memset(&uart_k, 0, sizeof(uart_k));
    emmc_power_on();
    run_.max_rounds = 100;
    run_.r0 = KW_CHIP_DATA_BASE;
    run_.r1 = 0x4342574Bu;
}

int use_medium(uint32_t medium)
{
#ifndef T_SHIPPED
    if (medium < 3)
        t_opt.emmc = medium;
#endif
    return medium == 3 ? KW_BL1_NOR : KW_BL1_EMMC == medium;
}

int use_trials(uint32_t n)
{
#ifndef T_SHIPPED
    t_opt.trials = n;
#endif
    return KW_BL1_TRIALS == n;
}

int main(int argc, char **argv)
{
    struct rlimit cpu = { 60, 60 };   /* a BL1 that hangs without touching a register ends here */
    uint32_t i, bad = 0;
    int a, wanted;

    setrlimit(RLIMIT_CPU, &cpu);
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        wanted = argc < 2;
        for (a = 1; a < argc; a++)
            wanted |= !strcmp(argv[a], tests[i].name);
        if (!wanted || !tests[i].fn)
            continue;
        cases = failures = 0;
        label[0] = 0;
        opt_default();
        tests[i].fn();
        printf("%-4s %-24s %5u cases, %s", tests[i].name, tests[i].title, cases, failures ? "FAILED" : "passed");
        if (failures)
            printf(": %u failures", failures);
        printf("\n");
        fflush(stdout);
        CHECK(cases, "no case ran");
        bad += failures != 0;
    }
    return bad != 0;
}
