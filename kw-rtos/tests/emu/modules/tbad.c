/* Imports two functions that only the firmware of its SDK exports. The loader reports the first.
 * 자체 SDK의 펌웨어만 내보내는 함수 두 개를 가져온다. 로더는 첫 번째를 보고한다. */
#include <kw/kw_module.h>
#include "fwapi.h"

static int mod_init(void)
{
    fw_report((uint32_t)fw_missing(1));
    fw_report((uint32_t)fw_missing_too(2));
    return 0;
}

KW_MODULE("tbad", 1, mod_init, 0);
