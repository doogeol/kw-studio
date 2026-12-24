/* The first application: the calls of the kernel, the device and the print functions as they are.
 *
 * This one file is built two ways (CMakeLists.txt): into the firmware "native", where kw_apps_start() starts it, and as the
 * program file hello_app.kwm for the firmware "native_mod", which loads it at run time. */
#include <kw/app.h>
#include <kw/drivers/serial.h>

static int hello_main(int argc, char **argv)
{
    const struct kw_device *con = kw_console_dev();

    if (con == NULL || kw_dev_get(con) != KW_OK)        /* no console, or it is not ready */
        return 1;
    (void)kw_printf("%s: %d argument(s), up %lu ms\n", argv[0], argc - 1, (unsigned long)kw_uptime_ms());
    kw_dev_put(con);
    return 0;
}
KW_APP("hello", 1, hello_main, 1024, KW_PRIO_LOWEST / 2);
