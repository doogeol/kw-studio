/* The first application: the calls of the kernel, the device and the print functions as they are.
 *
 * This one file is built two ways (CMakeLists.txt): into the firmware "native", where kw_apps_start() starts it, and as the
 * program file hello_app.kwm for the firmware "native_mod", which loads it at run time.
 * 첫 애플리케이션으로 커널 호출, 장치와 출력 함수를 그대로 쓴다. 파일 하나를 두 방식으로 빌드한다(CMakeLists.txt). 펌웨어
 * "native"에 넣으면 kw_apps_start()가 시작한다. 펌웨어 "native_mod"용 프로그램 파일 hello_app.kwm으로 만들면 실행 중에
 * 로드한다. */
#include <kw/app.h>
#include <kw/drivers/serial.h>

static int hello_main(int argc, char **argv)
{
    const struct kw_device *con = kw_console_dev();

    if (con == NULL || kw_dev_get(con) != KW_OK)        /* no console, or it is not ready / 콘솔이 없거나 준비되지 않았다. */
        return 1;
    (void)kw_printf("%s: %d argument(s), up %lu ms\n", argv[0], argc - 1, (unsigned long)kw_uptime_ms());
    kw_dev_put(con);
    return 0;
}
KW_APP("hello", 1, hello_main, 1024, KW_PRIO_LOWEST / 2);
