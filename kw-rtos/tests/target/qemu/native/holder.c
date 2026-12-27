/* An application that never ends and gives nothing back: a device reference, an open file and a running timer.
 * 종료되지 않고 장치 참조, 열린 파일, 동작 중인 타이머를 하나도 반환하지 않는 애플리케이션. */
#include <kw/app.h>
#include <kw/drivers/serial.h>
#include <kw/kw_fs.h>

static kw_timer_t timer;
static kw_file_t file;

static int holder_main(int argc, char **argv)
{
    const struct kw_device *con = kw_console_dev();

    (void)argc;
    (void)argv;
    if (con == NULL || kw_dev_get(con) != KW_OK)
        return 1;
    if (kw_fs_open(kw_fs_root(), &file, "/held", KW_FS_O_WRONLY | KW_FS_O_CREAT) != KW_OK ||
        kw_fs_write(&file, "held", 4) != 4)
        return 2;
    kw_timer_init(&timer, NULL, NULL);
    kw_timer_start(&timer, 1, 1);
    for (;;)
        (void)kw_thread_sleep(KW_MS(100));
}
KW_APP("holder", 1, holder_main, 1536, 4);
