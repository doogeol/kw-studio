/* Example program: `run /mod/counter_app.kwm 3` in the shell of modhost prints its exit code, 79.
 * 예제 프로그램이다. modhost 셸에서 `run /mod/counter_app.kwm 3`을 실행하면 종료 코드 79가 출력된다. */
#include <kw/kw.h>
#include <kw/kw_module.h>
#include "modhost.h"

static const int weights[] = { 3, 5, 7, 11 };
static int total;                           /* .bss / .bss 영역 */

static int add(int v)
{
    total += v;
    return total;
}

/* The first argument is a decimal number; 1 without it.
 * 첫 인자는 10진수다. 없으면 1이다. */
static int app_main(int argc, char **argv)
{
    int base = argc > 1 ? 0 : 1;
    unsigned i;

    if (argc > 1)
        for (; *argv[1] >= '0' && *argv[1] <= '9'; argv[1]++)
            base = base * 10 + (*argv[1] - '0');
    for (i = 0; i < sizeof(weights) / sizeof(weights[0]); i++)
        add(weights[i] * base);
    demo_report(total);                     /* 26 * base / 26 * base 값 */
    return total + 1;
}

KW_APP("counter", 1, app_main, 1024, KW_PRIO_LOWEST / 2);
