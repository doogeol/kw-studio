/* Uses one structure of the firmware: a firmware with another layout of it has to refuse this module. */
#include <kw/kw_module.h>
#include "fwapi.h"

static struct fw_obj o = { .a = 1000, .b = 20, .c = 3 };

static int mod_init(void)
{
    fw_report(fw_obj_sum(&o));
    return 0;
}

static void mod_exit(void) { }

KW_MODULE("tobj", 1, mod_init, mod_exit);
