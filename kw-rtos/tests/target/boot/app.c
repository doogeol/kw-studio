/* A firmware with a shell on the console of the simulator and with everything that an update needs. tests/emu/boot/run_update.py
 * types the commands. The order at the start is that of doc/boot.md; the confirmation is left to the command.
 * 시뮬레이터 콘솔에 셸을 두고 업데이트에 필요한 모든 기능을 갖춘 펌웨어다. tests/emu/boot/run_update.py가 명령을 입력한다.
 * doc/boot.md의 시동 순서를 따르되 확정은 명령으로 한다. */
#include "../kernel/test_image.h"
#include <kw/boot.h>
#include <kw/device.h>
#include <kw/diag.h>
#include <kw/kw_shell.h>
#include <kw/update.h>

/* A read takes the next byte of input: bit 8 set, or 0 if there is none. The runner has it.
 * 읽을 때마다 실행기가 가진 다음 입력 바이트에 비트 8을 설정해 받는다. 입력이 없으면 0이다. */
#define INPUT (*(volatile uint32_t *)0x40013000u)

static kw_shell_t sh;
static kw_thread_t main_thread;
static uint32_t main_stack[384] TEST_STACK, sh_stack[512] TEST_STACK;

FATAL_ENDS_THE_RUN

static int in(void *ctx, uint32_t timeout)
{
    uint32_t c, waited = 0;

    (void)ctx;
    while ((c = INPUT) == 0u) {
        if (timeout != KW_FOREVER && waited++ >= timeout)
            return KW_ETIMEOUT;
        (void)kw_thread_sleep(1);
    }
    return (int)(c & 0xFFu);
}

static void put(void *ctx, char c)
{
    (void)ctx;
    test_putc(c);
}

static void start(void *arg)
{
    static const kw_shell_io_t io = { .getc = in, .putc = put };
    int r;

    (void)arg;
    (void)kw_diag_init();                       /* nothing but in the image upd_diag / upd_diag 이미지에만 있다 */
    if (kw_dev_init(1) != 0 || kw_update_shell_init(NULL) != KW_OK)
        finish(0xE001);
    r = kw_update_init();
    (void)kw_thread_sleep(2);                   /* the other core is there by now, if somebody lets it go
                                                 * 다른 코어의 실행을 허용했다면 이때는 이미 동작 중이다 */
    kw_shell_init(&sh, &io);
    kw_shell_printf(&sh, "init %d, result %d, trial %d, cores online %u\nkw> ", r, (int)kw_update_result(), kw_boot_trial_pending(),
                    kw_cores_online());
    if (kw_shell_start(&sh, sh_stack, sizeof sh_stack, 6) != KW_OK)
        finish(0xE002);
}

int main(void)
{
    kw_kernel_init();
    if (kw_dev_init(0) != 0 ||
        kw_thread_create(&main_thread, "start", start, NULL, main_stack, sizeof main_stack, 5, KW_CORE(0)) != KW_OK)
        finish(0xE003);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
