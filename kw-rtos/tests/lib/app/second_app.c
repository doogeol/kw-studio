/* An application that waits for the test before it ends. */
#include <kw/app.h>

extern kw_sem_t second_go;

static int second_main(int argc, char **argv)
{
    (void)argv;
    if (kw_sem_take(&second_go, KW_FOREVER) != KW_OK)
        return 1;
    return -argc;
}
KW_APP("second", 65535, second_main, 4096, KW_PRIO_LOWEST);
