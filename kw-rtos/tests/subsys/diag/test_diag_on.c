/* Every option of component diag is on: the start of the component, its shell commands, and what the shell offers for them.
 * diag 구성 요소의 모든 옵션을 켜고 초기화, 셸 명령, 이를 위해 셸이 제공하는 기능을 시험한다. */
#include <stdlib.h>
#include <kw/boot.h>
#include <kw/counters.h>
#include <kw/crash.h>
#include <kw/diag.h>
#include <kw/ident.h>
#include <kw/kw_fs.h>
#include <kw/kw_module.h>
#include <kw/kw_shell.h>
#include <kw/log.h>
#include <kw/recovery.h>
#include <kw/supervise.h>
#include <kw/xfer.h>
#include "../../../subsys/diag/diag.h"
#include "kw_test.h"

/* ---- stand-ins for the boot information -------------------------------------------------------------
 * 부트 정보 대체 구현 */
static uint32_t request;
const struct kw_boot_info *kw_boot_info(void) { return NULL; }
uint32_t kw_boot_cores(void) { return KW_CFG_NUM_CORES; }
uint32_t kw_boot_request_bits(void) { return request; }
void kw_boot_reset(void) { abort(); }

/* ---- a stream that keeps the output and how it came ------------------------------------------------
 * 출력 내용과 출력 방식을 보관하는 스트림 */
static char out[1024];
static uint32_t out_len, writes;

static void put(void *ctx, char c)
{
    (void)ctx;
    if (out_len < sizeof(out) - 1u)
        out[out_len++] = c;
    out[out_len] = '\0';
}

static void put_all(void *ctx, const char *text, uint32_t len)
{
    writes++;
    while (len--)
        put(ctx, *text++);
}

static kw_shell_t shell;

static void begin(int with_write)
{
    kw_shell_io_t io = { .putc = put, .write = with_write ? put_all : NULL };

    kw_shell_init(&shell, &io);
    out_len = writes = 0;
    out[0] = '\0';
}

static const char *type(const char *s)
{
    out_len = 0;
    out[0] = '\0';
    while (*s != '\0')
        kw_shell_feed(&shell, *s++);
    return out;
}

static uint32_t count(const char *in, const char *what)
{
    uint32_t n = 0;

    while ((in = strstr(in, what)) != NULL) {
        in++;
        n++;
    }
    return n;
}

/* ---- tests -----------------------------------------------------------------------------------------
 * 테스트 */
static void test_diag_init(void)
{
    char line[16];
    const char *o;

    begin(1);
    CHECK(kw_shell_exec(&shell, strcpy(line, "version")) == KW_EINVAL);     /* nobody has registered it
         * 아직 아무도 등록하지 않았다 */
    CHECK(kw_log_level == 0 && kw_diag_init() == KW_RECOVERY_NORMAL && kw_log_level == KW_CFG_LOG_LEVEL);
    o = type("help\n");
    CHECK(strstr(o, "version") && strstr(o, "status") && strstr(o, "log") && strstr(o, "crash") && strstr(o, "reset"));
    CHECK(kw_diag_init() == KW_RECOVERY_NORMAL);            /* the commands stay registered once
                                                             * 명령은 한 번만 등록된 상태를 유지한다 */
    CHECK(count(type("help\n"), "reset") == 1);
    CHECK(kw_build_word() == 0x1d010203u && kw_build_id() == __kw_build_id);
}

static void test_shell_write(void)
{
    static const char line[] = "$KX,1,2*abcd\n";

    begin(1);
    kw_shell_write(&shell, line, sizeof(line) - 1u);
    CHECK(strcmp(out, line) == 0 && writes == 1);           /* one piece, no carriage return / 캐리지 리턴 없이 한 번에 보낸다 */
    kw_shell_puts(&shell, "x\n");
    CHECK(writes == 1 && strcmp(out + sizeof(line) - 1u, "x\r\n") == 0);
    begin(0);
    kw_shell_write(&shell, line, sizeof(line) - 1u);
    CHECK(strcmp(out, line) == 0 && writes == 0);
}

/* A command that receives, and one that runs another command and feeds it.
 * 입력을 받는 명령과 다른 명령을 실행해 입력을 전달하는 명령. */
static uint8_t got[64];
static uint32_t got_len, ends;
static int write_fails_at = -1, end_result, last_complete;

static int rx_write(void *ctx, const void *data, uint32_t len)
{
    (void)ctx;
    memcpy(got + got_len, data, len);
    got_len += len;
    return write_fails_at >= 0 && got_len == (uint32_t)write_fails_at ? KW_EIO : KW_OK;
}

static int rx_end(void *ctx, int complete)
{
    ends++;
    last_complete = complete;
    (void)ctx;
    return end_result;
}

static int cmd_inner(kw_shell_t *sh, int argc, char **argv)
{
    (void)argc;
    (void)argv;
    kw_shell_receive(sh, 10, rx_write, rx_end, NULL);
    return KW_OK;
}

static int outer_result;

static int cmd_outer(kw_shell_t *sh, int argc, char **argv)
{
    char line[24] = "inner";
    uint8_t next = 0;
    int r;

    (void)argc;
    (void)argv;
    r = kw_shell_exec(sh, line);
    CHECK(r == KW_OK && kw_shell_receive_result(sh) == KW_OK);
    while (kw_shell_receive_pending(sh) != 0u)
        kw_shell_feed(sh, (char)next++);
    outer_result = kw_shell_receive_result(sh);
    kw_shell_puts(sh, "last\n");
    return KW_OK;
}

static kw_shell_cmd_t inner = { "inner", "", cmd_inner, NULL }, outer = { "outer", "", cmd_outer, NULL };

static const char *transfer(const char *command, int fails_at, int result)
{
    got_len = ends = 0;
    write_fails_at = fails_at;
    end_result = result;
    return type(command);
}

static void test_shell_receive(void)
{
    const char *o;
    uint32_t i;

    begin(1);
    CHECK(kw_shell_register(&inner) == KW_OK && kw_shell_register(&outer) == KW_OK);
    CHECK(kw_shell_receive_pending(&shell) == 0 && kw_shell_receive_result(&shell) == KW_OK);
    o = transfer("outer\n", -1, KW_OK);
    CHECK(got_len == 10 && ends == 1 && last_complete == 1 && outer_result == KW_OK);
    for (i = 0; i < got_len; i++)
        CHECK(got[i] == i);
    CHECK(count(o, "kw> ") == 1 && strstr(o, "last\r\nkw> ") != NULL);      /* one prompt, behind the handler
         * 핸들러 뒤에 프롬프트 하나 */

    (void)transfer("outer\n", -1, KW_EVERSION);
    CHECK(outer_result == KW_EVERSION);
    (void)transfer("outer\n", 4, KW_OK);
    CHECK(outer_result == KW_EIO && got_len == 10);         /* later bytes that went well do not hide it
                                                             * 뒤에 온 바이트를 정상 처리해도 앞선 오류는 숨기지 않는다 */
    (void)transfer("outer\n", 4, KW_EVERSION);
    CHECK(outer_result == KW_EIO);                          /* the first error / 첫 오류 */

    o = transfer("inner\n", -1, KW_OK);                     /* as ever: fed from outside, the shell prints the prompt
                                                             * 평소처럼 외부에서 입력을 주면 셸이 프롬프트를 출력한다 */
    CHECK(count(o, "kw> ") == 0 && kw_shell_receive_pending(&shell) == 10);
    o = type("0123456789");
    CHECK(count(o, "kw> ") == 1 && kw_shell_receive_pending(&shell) == 0 && kw_shell_receive_result(&shell) == KW_OK);
    CHECK(kw_shell_unregister(&inner) == KW_OK && kw_shell_unregister(&outer) == KW_OK);
}

/* One spelling for every compiler, types that are long on some, and all numbers of arguments.
 * 모든 컴파일러에서 같은 표기를 사용한다. 일부 컴파일러에서 long인 타입과 가능한 모든 인수 개수를 시험한다. */
KW_COUNTER(loops);

static void test_macros(void)
{
    uint32_t u = 1;
    int32_t i = -1;
    uint8_t b = 2;
    static int object;

    KW_LOG_ERR("no argument");
    KW_LOG_WRN("%u %d %x %c", u, i, b, 'c');
    KW_LOG_INF("%u %u %u %u %u %u %u", 1u, 2u, 3u, 4u, 5u, u, u);
    KW_LOG_DBG("%d%% %s %p", i, "text", (void *)&object);
    if (u == 1u)
        KW_LOG_ERR("one statement %u", (unsigned)(uintptr_t)&object);
    else
        KW_LOG_ERR("the other");
    KW_COUNT(loops);
    KW_COUNT(loops);
    CHECK(loops == 2);
}

/* ---- the start after crashes --------------------------------------------------------------------------
 * 크래시 이후 시동 */
static uint32_t refused;
static void note_refused(void *ctx, const char *path, int error, uint32_t key)
{
    (void)ctx;
    (void)path;
    (void)error;
    (void)key;
    refused++;
}

/* The modules of the start are left out after several crashes and when the request says so.
 * 여러 번 크래시가 나거나 요청에서 지정하면 시동 모듈을 생략한다. */
static void test_start_list(void)
{
    static uint8_t mem[32 * 512];
    static kw_ramdisk_t disk;
    static kw_fs_t fs;
    uint32_t i;

    memset(mem, 0xFF, sizeof(mem));
    CHECK(kw_ramdisk_init(&disk, mem, sizeof(mem), 512, 32) == KW_OK);
    CHECK(kw_fs_format(&fs, &disk.dev) == KW_OK && kw_fs_mount(&fs, &disk.dev) == KW_OK && kw_fs_mkdir(&fs, "/mod") == KW_OK);
    CHECK(kw_fs_write_file(&fs, "/mod/a.kwm", "no module", 9) >= 0);
    CHECK(kw_fs_load_modules(&fs, "/mod", note_refused, NULL) == 1 && refused == 1);
    request = KW_BOOT_REQ_NO_MODULES;
    CHECK(kw_fs_load_modules(&fs, "/mod", note_refused, NULL) == 0 && refused == 1);
    request = ~KW_BOOT_REQ_NO_MODULES;
    CHECK(kw_fs_load_modules(&fs, "/mod", note_refused, NULL) == 1 && refused == 2);
    request = 0;
    for (i = 1; i <= KW_CFG_RECOVERY_HALT_AFTER; i++) {
        CHECK(kw_crash_boot(1) == i);
        kw_diag_recovery_init();
        CHECK(kw_recovery_level() ==
              (i < KW_CFG_RECOVERY_SAFE_AFTER ? KW_RECOVERY_NORMAL : i < KW_CFG_RECOVERY_HALT_AFTER ? KW_RECOVERY_SAFE : KW_RECOVERY_LAST));
        CHECK(kw_fs_load_modules(&fs, "/mod", note_refused, NULL) == (i < KW_CFG_RECOVERY_SAFE_AFTER));
    }
    kw_crash_healthy();
    kw_diag_recovery_init();
    CHECK(refused == 2u + KW_CFG_RECOVERY_SAFE_AFTER - 1u && kw_recovery_level() == KW_RECOVERY_NORMAL);
    CHECK(kw_fs_unmount(&fs) == KW_OK);
}

/* An application that has no table of its own.
 * 자체 표가 없는 애플리케이션. */
static void test_default_policy(void)
{
    CHECK(kw_recovery_rules[0].cause == KW_CRASH_FAULT_MODULE && kw_recovery_rules[0].action == KW_RECOVER_UNLOAD);
    CHECK(kw_recovery_rules[1].cause == 0 && kw_recovery_rules[1].action == KW_RECOVER_RESET);
}

KW_TESTS_BEGIN
    KW_TEST(test_diag_init)
    KW_TEST(test_shell_write)
    KW_TEST(test_shell_receive)
    KW_TEST(test_macros)
    KW_TEST(test_start_list)
    KW_TEST(test_default_policy)
KW_TESTS_END
