#include <kw/kw_module.h>
#include "twofile.h"

/* A function that a later version of modhost may offer. This declaration would stand in its modhost.h; `weak` makes the module
 * load without the function, too. */
int demo_new_feature(int x) __attribute__((weak));

int twofile_call(int op, int arg)
{
    if (op == 1 && KW_IMPORTED(demo_new_feature))
        return demo_new_feature(arg);
    return op * 1000 + arg;
}
