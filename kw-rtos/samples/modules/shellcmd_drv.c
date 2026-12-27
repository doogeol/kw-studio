/* Example driver module that adds a command to the shell of the firmware while it is loaded.
 * 로드돼 있는 동안 펌웨어 셸에 명령을 추가하는 예제 드라이버 모듈이다. */
#include <kw/kw.h>
#include <kw/kw_module.h>
#include <kw/kw_shell.h>

static int calls;

static int cmd_greet(kw_shell_t *sh, int argc, char **argv)
{
    calls++;
    kw_shell_printf(sh, "hello %s from a module (call %d)\n",
                    argc > 1 ? argv[1] : "there", calls);
    return KW_OK;
}

static kw_shell_cmd_t greet = { "greet", "[name]  say hello (from a module)", cmd_greet, 0 };

static int mod_init(void) { return kw_shell_register(&greet); }
static void mod_exit(void) { (void)kw_shell_unregister(&greet); }

KW_MODULE("shellcmd", 1, mod_init, mod_exit);
