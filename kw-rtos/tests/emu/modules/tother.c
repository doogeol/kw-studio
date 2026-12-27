/* Uses nothing that differs between the firmwares: every one loads it.
 * 펌웨어마다 달라지는 항목을 쓰지 않아 어느 펌웨어에서나 로드한다. */
#include <kw/kw_module.h>
#include "fwapi.h"

static int mod_init(void)
{
    fw_report((uint32_t)fw_present(100));
    return 0;
}

static void mod_exit(void) { }

KW_MODULE("tother", 1, mod_init, mod_exit);
