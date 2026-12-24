/* Every option of component diag is on: the start of the component, its shell commands, and what the shell offers for them. */
#include <kw/counters.h>
#include <kw/crash.h>
#include <kw/diag.h>
#include <kw/ident.h>
#include <kw/kw_shell.h>
#include <kw/log.h>
#include <kw/recovery.h>
#include <kw/supervise.h>
#include <kw/xfer.h>
#include "kw_test.h"

/* ---- a stream that keeps the output and how it came ------------------------------------------------ */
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

/* ---- tests ----------------------------------------------------------------------------------------- */
static void test_diag_init(void)
{
    char line[16];
    const char *o;

    begin(1);
    CHECK(kw_shell_exec(&shell, strcpy(line, "version")) == KW_EINVAL);     /* nobody has registered it */
    CHECK(kw_log_level == 0 && kw_diag_init() == KW_RECOVERY_NORMAL && kw_log_level == KW_CFG_LOG_LEVEL);
    o = type("help\n");
    CHECK(strstr(o, "version") && strstr(o, "status") && strstr(o, "log") && strstr(o, "crash") && strstr(o, "reset"));
    CHECK(kw_diag_init() == KW_RECOVERY_NORMAL);            /* the commands stay registered once */
    CHECK(count(type("help\n"), "reset") == 1);
    CHECK(kw_build_word() == 0x1d010203u && kw_build_id() == __kw_build_id);
}

static void test_shell_write(void)
{
    static const char line[] = "$KX,1,2*abcd\n";

    begin(1);
    kw_shell_write(&shell, line, sizeof(line) - 1u);
    CHECK(strcmp(out, line) == 0 && writes == 1);           /* one piece, no carriage return */
    kw_shell_puts(&shell, "x\n");
    CHECK(writes == 1 && strcmp(out + sizeof(line) - 1u, "x\r\n") == 0);
    begin(0);
    kw_shell_write(&shell, line, sizeof(line) - 1u);
    CHECK(strcmp(out, line) == 0 && writes == 0);
}

/* A command that receives, and one that runs another command and feeds it. */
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
    CHECK(count(o, "kw> ") == 1 && strstr(o, "last\r\nkw> ") != NULL);      /* one prompt, behind the handler */

    (void)transfer("outer\n", -1, KW_EVERSION);
    CHECK(outer_result == KW_EVERSION);
    (void)transfer("outer\n", 4, KW_OK);
    CHECK(outer_result == KW_EIO && got_len == 10);         /* later bytes that went well do not hide it */
    (void)transfer("outer\n", 4, KW_EVERSION);
    CHECK(outer_result == KW_EIO);                          /* the first error */

    o = transfer("inner\n", -1, KW_OK);                     /* as ever: fed from outside, the shell prints the prompt */
    CHECK(count(o, "kw> ") == 0 && kw_shell_receive_pending(&shell) == 10);
    o = type("0123456789");
    CHECK(count(o, "kw> ") == 1 && kw_shell_receive_pending(&shell) == 0 && kw_shell_receive_result(&shell) == KW_OK);
    CHECK(kw_shell_unregister(&inner) == KW_OK && kw_shell_unregister(&outer) == KW_OK);
}

/* One spelling for every compiler, types that are long on some, and all numbers of arguments. */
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

KW_TESTS_BEGIN
    KW_TEST(test_diag_init)
    KW_TEST(test_shell_write)
    KW_TEST(test_shell_receive)
    KW_TEST(test_macros)
KW_TESTS_END
