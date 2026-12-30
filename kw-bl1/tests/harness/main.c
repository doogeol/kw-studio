/* kw-bl1 host tests: runs the tests named on the command line (T1 .. T18), or all that this build has, and prints
 * one line each with the number of cases. "--cases FILE" before the names also writes the name of every case into FILE.
 * kw-bl1 호스트 테스트는 명령줄에서 지정한 테스트(T1 .. T18) 또는 이 빌드에 포함된 전체 테스트를 실행한다. 테스트마다 케이스
 * 수를 한 줄씩 출력한다. 이름 앞에 "--cases FILE"을 주면 각 케이스 이름도 FILE에 기록한다. */
#include <stdarg.h>
#include <stdio.h>
#ifndef __arm__
#include <sys/resource.h>
#endif
#include "host.h"

struct t_opt t_opt;
uint32_t t_sig_required;
static uint32_t cases, failures;
static const char *test;                /* name of the test that runs / 실행 중인 테스트 이름 */
static FILE *record;                    /* --cases: a line for each case, for tests/tools/test_inventory.py
                                         * --cases는 tests/tools/test_inventory.py를 위해 케이스당 한 줄씩 기록한다. */
static char label[200];

/* The shipped configurations have constants where these tests need variables, and no test hooks.
 * 배포 설정에는 이 테스트에 필요한 변수가 상수로 고정되어 있고 테스트 훅도 없다. */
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
    { "T15", "guards, each one alone", SWEEP(t15_guards) },
    { "T16", "guards, nothing through", SWEEP(t16_nothing_through) },
    { "T17", "storage lifetime", SWEEP(t17_lifetime) },
    { "T18", "device identity", t18_devices },
};

void t_case(const char *fmt, ...)
{
    va_list ap;

    cases++;
    va_start(ap, fmt);
    vsnprintf(label, sizeof(label), fmt, ap);
    va_end(ap);
    if (record)
        fprintf(record, "%s\t%s\n", test, label);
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
    t_opt = (struct t_opt){ KW_DT_BOOT_EMMC, KW_DT_BOOT_NOR, KW_DT_BOOT_STREAM, KW_CFG_BL1_TRIALS, KW_CFG_BL1_TRIAL_WDT_S, KW_CFG_BL1_ROUNDS,
                            KW_CFG_BL1_EMMC_RELIABLE, KW_CFG_BL1_VERSION, KW_DT_BOARD_ID, board_medium(), KW_DT_CODE_RAM_BASE,
                            0, 0, 0, 0, 0, 0 };
#else                                   /* the options of the reference board / 참조 보드의 옵션 */
    t_opt = (struct t_opt){ .emmc = 1, .nor = 1, .trials = 1, .rounds = 3, .reliable = 1, .version = 1, .board_id = 1,
                            .board_medium = 1, .code_base = 0x10000000 };
    t_sig_required = 0;
#endif
    memset(&emmc_k, 0, sizeof(emmc_k));
    memset(&nor_k, 0, sizeof(nor_k));
    memset(&uart_k, 0, sizeof(uart_k));
    only_slot = 0;
    emmc_power_on();
    run_.max_rounds = 100;
    run_.r0 = KW_DT_DATA_RAM_BASE;
    run_.r1 = 0x4342574Bu;
}

int use_medium(uint32_t medium)
{
#ifndef T_SHIPPED
    if (medium < 3)
        t_opt.emmc = medium;
#endif
    return medium == 3 ? KW_DT_BOOT_NOR : KW_DT_BOOT_EMMC == medium;
}

int use_trials(uint32_t n)
{
#ifndef T_SHIPPED
    t_opt.trials = n;
#endif
    return KW_CFG_BL1_TRIALS == n;
}

int main(int argc, char **argv)
{
    uint32_t i, bad = 0;
    int a, wanted;

#ifndef __arm__                         /* tests/qemu: ctest ends a program that hangs
                                         * tests/qemu에서 프로그램이 멈추면 ctest가 종료한다 */
    setrlimit(RLIMIT_CPU, &(struct rlimit){ 60, 60 });    /* a BL1 that hangs without touching a register ends here
                                                           * 레지스터에 접근하지 않고 멈춘 BL1은 여기서 끝낸다. */
#endif
    if (argc > 2 && !strcmp(argv[1], "--cases")) {
        record = fopen(argv[2], "w");
        if (!record) {
            perror(argv[2]);
            return 1;
        }
        argc -= 2;
        argv += 2;
    }
    for (i = 0; i < sizeof(tests) / sizeof(tests[0]); i++) {
        wanted = argc < 2;
        for (a = 1; a < argc; a++)
            wanted |= !strcmp(argv[a], tests[i].name);
        if (!wanted || !tests[i].fn)
            continue;
        cases = failures = forbidden_accesses = 0;
        test = tests[i].name;
        label[0] = 0;
        opt_default();
        tests[i].fn();
        printf("%-4s %-24s %5u cases, %s", tests[i].name, tests[i].title, cases, failures ? "FAILED" : "passed");
        if (failures)
            printf(": %u failures", failures);
        if (forbidden_accesses)
            printf(", %u forbidden accesses", forbidden_accesses);
        printf("\n");
        fflush(stdout);
        CHECK(cases, "no case ran");
        bad += failures != 0;
    }
    if (record && fclose(record))
        bad++;
    return bad != 0;
}
