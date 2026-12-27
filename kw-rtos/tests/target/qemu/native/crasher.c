/* An application with the usual mistake: a bad pointer for %s. The fault comes in the middle of kw_printf().
 * %s에 잘못된 포인터를 넘기는 흔한 실수가 있는 애플리케이션이다. kw_printf() 실행 도중 폴트가 발생한다. */
#include <kw/app.h>

static int crasher_main(int argc, char **argv)
{
    const char *volatile nothing = (const char *)0x70000000u;   /* the chip has nothing there / 칩의 해당 위치에 아무것도 없다 */

    (void)argc;
    (void)kw_printf("%s: %s\n", argv[0], nothing);
    return 0;
}
KW_APP("crasher", 1, crasher_main, 512, 4);
