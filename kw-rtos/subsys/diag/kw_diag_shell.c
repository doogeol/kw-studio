/* The shell commands of component diag. The handlers live beside what they show (diag.h); reset has no part of its own.
 * diag 구성 요소의 셸 명령이다. 핸들러는 표시할 내용을 담당하는 코드 옆에 있다(diag.h). reset은 별도 담당 코드가 없다. */
#include "diag.h"
#include <kw/boot.h>
#include <kw/kw_arch.h>

static int cmd_reset(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    (void)argc;
    (void)argv;
#if KW_CFG_BOOT
    kw_boot_reset();                /* syncs storage first / 저장 장치부터 동기화한다 */
#else
    kw_arch_reset();
    return KW_OK;
#endif
}

static kw_shell_cmd_t commands[] = {
    { "version", "what this image is", kw_diag_cmd_version, NULL },
    { "status", "cores, threads, devices", kw_diag_cmd_status, NULL },
#if KW_CFG_LOG_LEVEL > 0
    { "log", "log [0..4]: kept records, or the level", kw_diag_cmd_log, NULL },
#endif
#if KW_CFG_CRASH_RECORD
    { "crash", "crash [clear]: the record of the last crash", kw_diag_cmd_crash, NULL },
#endif
    { "reset", "restart the system", cmd_reset, NULL },
};

void kw_diag_shell_init(void)
{
    uint32_t i;

    for (i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
        (void)kw_shell_register(&commands[i]);          /* a name that is taken stays with its owner
                                                         * 이미 사용 중인 이름은 기존 소유자에게 남는다 */
}
