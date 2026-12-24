/* Example application module: main() runs in its own thread; when it
 * returns, the module is released. */
#include "kw/kw.h"
#include "kw/kw_module.h"
#include "modhost.h"

static const int weights[] = { 3, 5, 7, 11 };
static int total;                           /* .bss */

static int add(int v)
{
    total += v;
    return total;
}

static int app_main(void *arg)
{
    int base = (int)(uintptr_t)arg;
    unsigned i;

    for (i = 0; i < sizeof(weights) / sizeof(weights[0]); i++)
        add(weights[i] * base);
    demo_report(total);                     /* 26 * base */
    return total + 1;
}

KW_APP("counter", 1, app_main, 1024, KW_PRIO_LOWEST / 2);
