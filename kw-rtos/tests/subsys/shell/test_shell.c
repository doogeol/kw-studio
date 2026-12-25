/* kw-rtos host tests: shell. */
#include "kw_test_pool.h"
#include <kw/kw_shell.h>
#include <kw/kw_module.h>

/* ---- 29. shell --------------------------------------------------------- */
static kw_shell_t shell;
static uint32_t shell_stack[1024];
static kw_pipe_t sh_in;
static uint8_t sh_in_buf[128];
static char sh_out[8192];
static volatile uint32_t sh_out_len;
static volatile uint32_t sh_line_ticks;     /* what a line feed takes, as on a slow port */

static int sh_getc(void *ctx, uint32_t timeout)
{
    uint8_t c;
    (void)ctx;
    return kw_pipe_read(&sh_in, &c, 1, timeout) == 1 ? c : -1;
}

static void sh_putc(void *ctx, char c)
{
    (void)ctx;
    if (sh_out_len < sizeof(sh_out) - 1)
        sh_out[sh_out_len++] = c;
    if (c == '\n' && sh_line_ticks)
        kw_thread_sleep(sh_line_ticks);
}

/* Type a line at the shell and return what it printed. */
static const char *sh_type(const char *text)
{
    sh_out_len = 0;
    kw_pipe_write(&sh_in, text, (uint32_t)strlen(text), KW_FOREVER);
    kw_thread_sleep(8);
    sh_out[sh_out_len] = 0;
    return sh_out;
}

static int my_cmd(kw_shell_t *sh, int argc, char **argv)
{
    kw_shell_printf(sh, "[%d|%s|%5d|%-5u|%04x|%c|%%]\n", argc, argv[argc - 1],
                    -42, 7u, 0xabu, 'z');
    return KW_OK;
}

static void sh_victim(void *arg)
{
    (void)arg;
    for (;;)
        kw_thread_sleep(1000);
}

static kw_mutex_t kept;
static volatile int keep;

/* Holds a mutex while keep is set, then sleeps for ever. */
static void sh_keeper(void *arg)
{
    (void)arg;
    CHECK(kw_mutex_lock(&kept, KW_FOREVER) == KW_OK);
    while (keep)
        kw_thread_sleep(1);
    CHECK(kw_mutex_unlock(&kept) == KW_OK);
    for (;;)
        kw_thread_sleep(1000);
}

static void sh_waiter(void *arg)
{
    (void)arg;
    if (kw_mutex_lock(&kept, KW_FOREVER) == KW_OK)
        kw_mutex_unlock(&kept);
}

/* kill refuses a thread that holds a mutex, contended or not: nobody could ever unlock it. */
static void kill_and_mutexes(void)
{
    kw_thread_t *k, *w;
    const char *o;

    kw_mutex_init(&kept);
    keep = 1;
    k = spawn("keeper", sh_keeper, NULL, 15, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    o = sh_type("kill keeper\n");
    CHECK(strstr(o, "error: keeper holds a mutex") && !strstr(o, "ok"));
    CHECK(kept.owner == k && kw_thread_state(k) != KW_THREAD_DEAD);
    w = spawn("kwaiter", sh_waiter, NULL, 14, KW_AFFINITY_ANY);
    kw_thread_sleep(3);
    o = sh_type("kill keeper\n");
    CHECK(strstr(o, "error: keeper holds a mutex") && kept.owner == k);
    keep = 0;
    CHECK(kw_thread_join(w, 2000) == KW_OK);
    kw_thread_sleep(3);
    o = sh_type("kill keeper\n");                          /* it has none any more */
    CHECK(strstr(o, "ok") && kw_thread_join(k, 2000) == KW_OK);
    CHECK(kw_mutex_lock(&kept, KW_NO_WAIT) == KW_OK && kw_mutex_unlock(&kept) == KW_OK);
}

/* The ticks that the port takes for the lines before it do not count as idle time of a core: no IDLE% above 100. */
static void cores_on_a_slow_port(void)
{
    const char *line;
    uint32_t c, idle;

    sh_line_ticks = (uint32_t)kw_tick_get() + 100u;         /* more than all the time so far */
    (void)sh_type("cores\n");
    kw_thread_sleep((KW_CFG_NUM_CORES + 2u) * sh_line_ticks + 50u);     /* the echo, the title, a line per core */
    sh_line_ticks = 0;
    sh_out[sh_out_len] = 0;
    line = strstr(sh_out, "IDLE%");
    for (c = 0; c < KW_CFG_NUM_CORES; c++) {
        line = line ? strchr(line + 1, '\n') : NULL;
        CHECK(line && sscanf(line, "%*u %*s %*s %*u %*u %u", &idle) == 1 && idle <= 100u);
    }
    CHECK(line && strstr(line, "kw> "));                    /* it was the whole answer */
}

static void test_shell(void)
{
    static uint8_t arena[2048] __attribute__((aligned(8)));
    static kw_shell_cmd_t extra = { "mine", "test command", my_cmd, NULL };
    kw_shell_io_t io = { sh_getc, sh_putc, NULL };
    kw_thread_t *v;
    const char *o;
    int i;

    kw_mod_init(arena, sizeof(arena));
    kw_mod_shell_init(NULL);
    kw_pipe_init(&sh_in, sh_in_buf, sizeof(sh_in_buf));
    kw_shell_init(&shell, &io);
    CHECK(kw_shell_start(&shell, shell_stack, sizeof(shell_stack), 6) == KW_OK);
    v = spawn("victim", sh_victim, NULL, 15, KW_CORE(0));
    kw_thread_sleep(3);

    o = sh_type("help\r");
    CHECK(strstr(o, "ps") && strstr(o, "insmod") && strstr(o, "taskset") && strstr(o, "kw> "));
    o = sh_type("ps\r\n");                                  /* CR LF = one line */
    CHECK(strstr(o, "victim") && strstr(o, "sleeping") && strstr(o, "runner") && strstr(o, "shell"));
    CHECK(strstr(strstr(o, "kw> ") + 1, "kw> ") == NULL);   /* exactly one prompt */
    o = sh_type("cores\n");
    CHECK(strstr(o, "online") && !strstr(o, "offline"));
    cores_on_a_slow_port();
    o = sh_type("uptime\n");
    CHECK(strstr(o, " ticks)"));
    o = sh_type("echo  one   two\n");
    CHECK(strstr(o, "\r\none two\r\n"));
    o = sh_type("nosuch\n");
    CHECK(strstr(o, "command not found"));
    o = sh_type("ecx\b\bcho fixed\n");                       /* backspace editing */
    CHECK(strstr(o, "\r\nfixed\r\n"));
    o = sh_type("garbage\x03" "echo clean\n");              /* Ctrl-C drops the line */
    CHECK(strstr(o, "\r\nclean\r\n") && !strstr(o, "not found"));
    o = sh_type("\x1b[A\n");                                /* up arrow: last command */
    CHECK(strstr(o, "\r\nclean\r\n"));
    o = sh_type("\x1b[A\x1b[A\x1b[B\n");                    /* up, up, down */
    CHECK(strstr(o, "\r\nclean\r\n"));
    for (i = 0; i <= KW_CFG_SHELL_HISTORY; i++) {           /* one line more than the history holds */
        char cmd[16];
        snprintf(cmd, sizeof(cmd), "echo line%d\n", i);
        sh_type(cmd);
    }
    CHECK(shell.hist_count == KW_CFG_SHELL_HISTORY);
    for (i = 0; i <= KW_CFG_SHELL_HISTORY; i++)             /* one step further up than there are lines */
        sh_type("\x1b[A");
    o = sh_type("\n");
    CHECK(strstr(o, "\r\nline1\r\n"));                      /* the oldest that is left */
    o = sh_type("a b c d e f g h i\n");
    CHECK(strstr(o, "too many arguments"));

    /* Thread control from the shell. */
    o = sh_type("suspend victim\n");
    CHECK(strstr(o, "ok"));
    kw_thread_sleep(3);
    CHECK(kw_thread_get_info(v, &shell.threads[0]) == KW_OK && v->suspend_req);
    o = sh_type("resume victim\n");
    CHECK(strstr(o, "ok") && !v->suspend_req);
    o = sh_type("prio victim 9\n");
    CHECK(strstr(o, "ok") && v->base_prio == 9);
    o = sh_type("taskset victim 0x1\n");
    CHECK(strstr(o, "ok") && kw_thread_get_affinity(v) == 1);
    o = sh_type("taskset victim 0\n");
    CHECK(strstr(o, "error: invalid argument"));
    o = sh_type("prio victim\n");
    CHECK(strstr(o, "usage: prio"));
    /* A number that does not fit 32 bits is none: 4294967296 would be 0, the highest priority, and 0x100000001 core 0. */
    o = sh_type("prio victim 4294967296\n");
    CHECK(strstr(o, "usage: prio") && v->base_prio == 9);
    o = sh_type("prio victim 0x100000003\n");
    CHECK(strstr(o, "usage: prio") && v->base_prio == 9);
    o = sh_type("taskset victim 4294967297\n");
    CHECK(strstr(o, "usage: taskset"));
    o = sh_type("taskset victim 0xFFFFFFFF\n");             /* the largest one that does */
    CHECK(strstr(o, "ok"));
    o = sh_type("taskset victim 4294967295\n");
    CHECK(strstr(o, "ok"));
    {
        char cmd[40];

        snprintf(cmd, sizeof(cmd), "suspend 1%08x\n", (unsigned)(uintptr_t)v);     /* one digit too many */
        o = sh_type(cmd);
        CHECK(strstr(o, "no such thread") && !v->suspend_req);
        snprintf(cmd, sizeof(cmd), "suspend 0%08x77\n", (unsigned)(uintptr_t)v);
        o = sh_type(cmd);
        CHECK(strstr(o, "no such thread") && !v->suspend_req);
    }
    o = sh_type("kill nobody\n");
    CHECK(strstr(o, "no such thread: nobody"));
    {
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "kill %08x\n", (unsigned)(uintptr_t)v);  /* by ps ID */
        o = sh_type(cmd);
        CHECK(strstr(o, "ok"));
    }
    CHECK(kw_thread_join(v, 2000) == KW_OK);
    o = sh_type("ps\n");
    CHECK(!strstr(o, "victim"));
    o = sh_type("kill 12345678\n");                         /* stale / made-up ID */
    CHECK(strstr(o, "no such thread"));
    kill_and_mutexes();

    /* Registered commands. */
    CHECK(kw_shell_register(&extra) == KW_OK);
    o = sh_type("mine x y\n");
    CHECK(strstr(o, "[3|y|  -42|7    |00ab|z|%]"));
    o = sh_type("help\n");
    CHECK(strstr(o, "mine") && strstr(o, "test command"));
    CHECK(kw_shell_unregister(&extra) == KW_OK);
    CHECK(kw_shell_unregister(&extra) == KW_EINVAL);
    o = sh_type("mine\n");
    CHECK(strstr(o, "command not found"));

    /* Modules: the image is sent after the command, as raw bytes. */
    o = sh_type("lsmod\n");
    CHECK(strstr(o, "bytes free for modules"));
    o = sh_type("rmmod nothing\n");
    CHECK(strstr(o, "error: invalid argument"));
    o = sh_type("insmod 5\n");
    CHECK(strstr(o, "usage: insmod"));
    o = sh_type("insmod 40\n");
    CHECK(strstr(o, "send 40 bytes") && !strstr(o, "kw> "));    /* waiting for data */
    o = sh_type("help\nhelp\nhelp\nhelp\nhelp\nhelp\nhelp\nhelp\n");  /* 40 bytes of "file" */
    CHECK(strstr(o, "error: not a valid module") && strstr(o, "kw> ") && !strstr(o, "taskset"));
    o = sh_type("echo back\n");
    CHECK(strstr(o, "\r\nback\r\n"));                       /* command mode again */
    o = sh_type("insmod 64\n");
    CHECK(strstr(o, "send 64 bytes"));
    sh_out_len = 0;
    kw_tick_advance(KW_MS(3000) + 5);                       /* the sender goes silent */
    kw_thread_sleep(5);
    sh_out[sh_out_len] = 0;
    CHECK(strstr(sh_out, "transfer timed out"));
    o = sh_type("echo alive\n");
    CHECK(strstr(o, "\r\nalive\r\n"));
    CHECK(kw_thread_abort(&shell.thread) == KW_OK && kw_thread_join(&shell.thread, 2000) == KW_OK);
}

/* kw_shell_printf() without a thread: everything is out when it returns, and where its buffer ends does not show. */
static void test_shell_printf(void)
{
    kw_shell_io_t io = { NULL, sh_putc, NULL };
    char text[80], want[100];
    uint32_t len, n;

    kw_shell_init(&shell, &io);
    for (len = 0; len < sizeof(text); len++) {      /* the line feeds at every place of the buffer */
        memset(text, 'x', len);
        text[len] = 0;
        n = (uint32_t)snprintf(want, sizeof(want), "\r\n%s\r\n\r\n-0042", text);
        sh_out_len = 0;
        kw_shell_printf(&shell, "\n%s\n\n%05d", text, -42);
        CHECK(sh_out_len == n && memcmp(sh_out, want, n) == 0);
    }
    sh_out_len = 0;
    kw_shell_printf(&shell, "%d %q %d\n", 1, 2);    /* the rest of a format it does not know is copied */
    CHECK(sh_out_len == 9 && memcmp(sh_out, "1 %q %d\r\n", 9) == 0);
}

KW_TESTS_BEGIN
    KW_TEST(test_shell)
    KW_TEST(test_shell_printf)
KW_TESTS_END
