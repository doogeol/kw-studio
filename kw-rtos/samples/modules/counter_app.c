/* Example program: `run /mod/counter_app.kwm 3` in the shell of modhost prints its exit code, 79. */
#include <kw/kw.h>
#include <kw/kw_module.h>
#include "modhost.h"

static const int weights[] = { 3, 5, 7, 11 };
static int total;                           /* .bss */

static int add(int v)
{
    total += v;
    return total;
}

/* The first argument is a decimal number; 1 without it. */
static int app_main(int argc, char **argv)
{
    int base = argc > 1 ? 0 : 1;
    unsigned i;

    if (argc > 1)
        for (; *argv[1] >= '0' && *argv[1] <= '9'; argv[1]++)
            base = base * 10 + (*argv[1] - '0');
    for (i = 0; i < sizeof(weights) / sizeof(weights[0]); i++)
        add(weights[i] * base);
    demo_report(total);                     /* 26 * base */
    return total + 1;
}

KW_APP("counter", 1, app_main, 1024, KW_PRIO_LOWEST / 2);
