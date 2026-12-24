/* An application with the usual mistake: a bad pointer for %s. The fault comes in the middle of kw_printf(). */
#include <kw/app.h>

static int crasher_main(int argc, char **argv)
{
    const char *volatile nothing = (const char *)0x70000000u;   /* the chip has nothing there */

    (void)argc;
    (void)kw_printf("%s: %s\n", argv[0], nothing);
    return 0;
}
KW_APP("crasher", 1, crasher_main, 512, 4);
