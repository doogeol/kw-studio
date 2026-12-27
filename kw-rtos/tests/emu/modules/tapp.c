/* A program with the KW_APP() form: reports the running sum of the characters of its arguments.
 * KW_APP() 형식의 프로그램이다. 인수로 받은 문자 값의 누적 합을 보고한다. */
#include <kw/kw.h>
#include <kw/kw_module.h>
#include "fwapi.h"

static int app_main(int argc, char **argv)
{
    int i, sum = 0;
    for (i = 0; i < argc; i++) {
        const char *s = argv[i];
        while (*s)
            sum += *s++;
        fw_report((uint32_t)sum);
    }
    fw_report(argv[argc] == 0 ? 0x600Du : 0xBADu);
    return argc * 100 + 3;
}

KW_APP("tapp", 1, app_main, 1024, 10);
