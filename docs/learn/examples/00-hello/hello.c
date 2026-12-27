#include <kw/app.h>
#include <kw/drivers/serial.h>
#include "test_host.h"

static int hello(int argc, char **argv)
{
    const struct kw_device *port = kw_console_dev();
    if (port == NULL || kw_dev_get(port) != KW_OK)
        test_exit(1);

    int n = kw_printf("%s: 첫 실행, 인자 %d개\n", argv[0], argc - 1);
    kw_dev_put(port);
    test_exit(n < 0 ? 2u : 0u);  /* 이 실습에서만 시뮬레이터도 함께 종료한다. */
}

KW_APP("hello", 1, hello, 1024, 4);
