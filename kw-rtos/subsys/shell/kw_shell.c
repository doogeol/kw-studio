/* kw-rtos micro shell. Built only on public kernel and module APIs. */
#include <stdarg.h>
#include <string.h>
#include "kw/kw_shell.h"

#define PROMPT "kw> "
#define RAW_TIMEOUT KW_MS(3000)     /* silence that aborts a module transfer */

static kw_shell_cmd_t *extra_cmds;
static kw_spinlock_t cmd_lock;

/* ---- output ------------------------------------------------------------ */
static void out(kw_shell_t *sh, char c)
{
    if (c == '\n')
        sh->io.putc(sh->io.ctx, '\r');
    sh->io.putc(sh->io.ctx, c);
}

void kw_shell_puts(kw_shell_t *sh, const char *s)
{
    while (*s)
        out(sh, *s++);
}

static void put_num(kw_shell_t *sh, uint32_t v, unsigned base, int neg,
                    int width, int left, char pad)
{
    char tmp[12];
    int n = 0, len;

    do {
        tmp[n++] = "0123456789abcdef"[v % base];
        v /= base;
    } while (v);
    if (neg)
        tmp[n++] = '-';
    len = n;
    if (!left)
        for (; len < width; len++)
            out(sh, pad);
    while (n)
        out(sh, tmp[--n]);
    for (; len < width; len++)
        out(sh, ' ');
}

void kw_shell_printf(kw_shell_t *sh, const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    for (; *fmt; fmt++) {
        int left = 0, width = 0;
        char pad = ' ';

        if (*fmt != '%') {
            out(sh, *fmt);
            continue;
        }
        fmt++;
        if (*fmt == '-') {
            left = 1;
            fmt++;
        }
        if (*fmt == '0') {
            pad = '0';
            fmt++;
        }
        while (*fmt >= '0' && *fmt <= '9')
            width = width * 10 + (*fmt++ - '0');
        if (*fmt == 'l')
            fmt++;
        switch (*fmt) {
        case 's': {
            const char *s = va_arg(ap, const char *);
            int len = (int)strlen(s ? s : (s = "(null)"));
            if (!left)
                for (; len < width; len++)
                    out(sh, ' ');
            kw_shell_puts(sh, s);
            for (; len < width; len++)
                out(sh, ' ');
            break;
        }
        case 'c':
            out(sh, (char)va_arg(ap, int));
            break;
        case 'd': {
            int v = va_arg(ap, int);
            put_num(sh, v < 0 ? 0u - (uint32_t)v : (uint32_t)v, 10, v < 0,
                    width, left, pad);
            break;
        }
        case 'u':
            put_num(sh, va_arg(ap, unsigned), 10, 0, width, left, pad);
            break;
        case 'x':
            put_num(sh, va_arg(ap, unsigned), 16, 0, width, left, pad);
            break;
        case 'p':
            put_num(sh, (uint32_t)(uintptr_t)va_arg(ap, void *), 16, 0, 8, 0, '0');
            break;
        case '%':
            out(sh, '%');
            break;
        default:
            goto done;          /* unknown conversion: stop, do not misread args */
        }
    }
done:
    va_end(ap);
}

/* ---- helpers ----------------------------------------------------------- */
static const char *err_name(int r)
{
    switch (r) {
    case KW_OK:       return "ok";
    case KW_ETIMEOUT: return "timeout";
    case KW_EAGAIN:   return "would block";
    case KW_EINVAL:   return "invalid argument";
    case KW_EISR:     return "not allowed here";
    case KW_EPERM:    return "not permitted";
    case KW_ENOMEM:   return "out of memory";
    case KW_EBUSY:    return "busy";
    case KW_EEXIST:   return "already exists";
    case KW_ENOEXEC:  return "not a valid module";
    case KW_EVERSION: return "module built for another kernel image";
    case -11:         return "no such file or directory";
    case -12:         return "no space left";
    case -13:         return "I/O error";
    }
    return "failed";
}

static int report(kw_shell_t *sh, int r)
{
    if (r == KW_OK)
        kw_shell_puts(sh, "ok\n");
    else
        kw_shell_printf(sh, "error: %s (%d)\n", err_name(r), r);
    return r;
}

static int usage(kw_shell_t *sh, const char *text)
{
    kw_shell_printf(sh, "usage: %s\n", text);
    return KW_EINVAL;
}

/* Decimal or 0x-hex. Returns 0 if `s` is not a number. */
static int parse_u32(const char *s, uint32_t *out_v)
{
    uint32_t v = 0, base = 10;

    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        s += 2;
    }
    if (!*s)
        return 0;
    for (; *s; s++) {
        uint32_t d;
        if (*s >= '0' && *s <= '9')
            d = (uint32_t)(*s - '0');
        else if (base == 16 && (*s | 0x20) >= 'a' && (*s | 0x20) <= 'f')
            d = (uint32_t)((*s | 0x20) - 'a') + 10;
        else
            return 0;
        v = v * base + d;
    }
    *out_v = v;
    return 1;
}

/* A thread by name or by the ID that `ps` prints. Only threads the kernel
 * currently lists are returned, so a stale or mistyped ID is never used. */
static kw_thread_t *find_thread(kw_shell_t *sh, const char *arg)
{
    uint32_t n = kw_thread_list(sh->threads, KW_CFG_SHELL_THREADS), i, id = 0;
    int is_num;
    char hex[12] = "0x";

    for (i = 0; i < n; i++)
        if (sh->threads[i].name && strcmp(sh->threads[i].name, arg) == 0)
            return (kw_thread_t *)(uintptr_t)sh->threads[i].thread;
    strncpy(hex + 2, arg, sizeof(hex) - 3);     /* IDs are typed without 0x */
    hex[sizeof(hex) - 1] = 0;
    is_num = parse_u32(hex, &id);
    for (i = 0; is_num && i < n; i++)
        if ((uint32_t)(uintptr_t)sh->threads[i].thread == id)
            return (kw_thread_t *)(uintptr_t)sh->threads[i].thread;
    kw_shell_printf(sh, "no such thread: %s\n", arg);
    return NULL;
}

/* ---- built-in commands ------------------------------------------------- */
static int cmd_help(kw_shell_t *sh, int argc, char **argv);

static int cmd_ps(kw_shell_t *sh, int argc, char **argv)
{
    static const char *const state[] = { "-", "ready", "running", "blocked",
                                         "suspended", "dead", "sleeping" };
    uint32_t n = kw_thread_list(sh->threads, KW_CFG_SHELL_THREADS), i;

    (void)argc;
    (void)argv;
    kw_shell_puts(sh, "ID       NAME         STATE     PRI CPU AFFINITY STACK-FREE SWITCHES CPU-MS\n");
    for (i = 0; i < n; i++) {
        const kw_thread_info_t *t = &sh->threads[i];
        kw_shell_printf(sh, "%p %-12s %-9s %3u ", (void *)(uintptr_t)t->thread,
                        t->name ? t->name : "?", state[t->state < 7 ? t->state : 0],
                        t->prio);
        if (t->cpu == 0xFF)
            kw_shell_puts(sh, "  -");
        else
            kw_shell_printf(sh, "%3u", t->cpu);
        kw_shell_printf(sh, " %08x %10u %8u %u\n", t->affinity, t->stack_unused,
                        t->switches, (uint32_t)(t->run_us / 1000u));
    }
    return KW_OK;
}

static int cmd_cores(kw_shell_t *sh, int argc, char **argv)
{
    uint32_t c, now = (uint32_t)kw_tick_get();

    (void)argc;
    (void)argv;
    kw_shell_puts(sh, "CPU STATE   RUNNING      WAITING SWITCHES IDLE%\n");
    for (c = 0; c < KW_CFG_NUM_CORES; c++) {
        kw_core_info_t ci;
        (void)kw_core_get_info(c, &ci);
        kw_shell_printf(sh, "%3u %-7s %-12s %7u %8u %5u\n", c,
                        ci.online ? "online" : "offline", ci.current_name,
                        ci.ready, ci.switches,
                        now ? (uint32_t)(ci.idle_ticks * 100u / now) : 0u);
    }
    return KW_OK;
}

static int thread_op(kw_shell_t *sh, int argc, char **argv,
                     int (*op)(kw_thread_t *), const char *text)
{
    kw_thread_t *t;
    if (argc != 2)
        return usage(sh, text);
    t = find_thread(sh, argv[1]);
    return t ? report(sh, op(t)) : KW_EINVAL;
}

static int cmd_kill(kw_shell_t *sh, int argc, char **argv)
{
    return thread_op(sh, argc, argv, kw_thread_abort, "kill <thread>");
}

static int cmd_suspend(kw_shell_t *sh, int argc, char **argv)
{
    return thread_op(sh, argc, argv, kw_thread_suspend, "suspend <thread>");
}

static int cmd_resume(kw_shell_t *sh, int argc, char **argv)
{
    return thread_op(sh, argc, argv, kw_thread_resume, "resume <thread>");
}

static int cmd_prio(kw_shell_t *sh, int argc, char **argv)
{
    kw_thread_t *t;
    uint32_t p;
    if (argc != 3 || !parse_u32(argv[2], &p) || p > 255)
        return usage(sh, "prio <thread> <0..lowest>");
    t = find_thread(sh, argv[1]);
    return t ? report(sh, kw_thread_set_priority(t, (uint8_t)p)) : KW_EINVAL;
}

static int cmd_taskset(kw_shell_t *sh, int argc, char **argv)
{
    kw_thread_t *t;
    uint32_t mask;
    if (argc != 3 || !parse_u32(argv[2], &mask))
        return usage(sh, "taskset <thread> <core mask, e.g. 0x3>");
    t = find_thread(sh, argv[1]);
    return t ? report(sh, kw_thread_set_affinity(t, mask)) : KW_EINVAL;
}

static int cmd_uptime(kw_shell_t *sh, int argc, char **argv)
{
    uint32_t ms = (uint32_t)kw_uptime_ms();
    (void)argc;
    (void)argv;
    kw_shell_printf(sh, "%u.%03u s (%u ticks)\n", ms / 1000u, ms % 1000u,
                    (uint32_t)kw_tick_get());
    return KW_OK;
}

static int cmd_echo(kw_shell_t *sh, int argc, char **argv)
{
    int i;
    for (i = 1; i < argc; i++)
        kw_shell_printf(sh, "%s%s", i > 1 ? " " : "", argv[i]);
    out(sh, '\n');
    return KW_OK;
}

static int cmd_lsmod(kw_shell_t *sh, int argc, char **argv)
{
    kw_mod_status_t st[8];
    uint32_t n = kw_mod_list(st, 8), i;

    (void)argc;
    (void)argv;
    kw_shell_puts(sh, "NAME            VER TYPE   STATE   REFS ADDRESS  SIZE\n");
    for (i = 0; i < n; i++) {
        kw_shell_printf(sh, "%-15s %3u %-6s ", st[i].name, st[i].version,
                        st[i].type == KW_MOD_APP ? "app" : "driver");
        if (st[i].state == KW_MOD_STATE_EXITED)
            kw_shell_printf(sh, "exit=%-2d", st[i].exit_code);
        else
            kw_shell_puts(sh, "live   ");
        kw_shell_printf(sh, " %4u %p %u\n", st[i].refs, st[i].base, st[i].size);
    }
    kw_shell_printf(sh, "%u bytes free for modules\n", kw_mod_free_bytes());
    return KW_OK;
}

static int cmd_rmmod(kw_shell_t *sh, int argc, char **argv)
{
    if (argc != 2)
        return usage(sh, "rmmod <module>");
    return report(sh, kw_mod_unload(argv[1]));
}

static int insmod_write(void *ctx, const void *data, uint32_t len)
{
    return kw_mod_load_write(&((kw_shell_t *)ctx)->loader, data, len);
}

static int insmod_end(void *ctx, int complete)
{
    kw_shell_t *sh = (kw_shell_t *)ctx;
    return kw_mod_load_end(&sh->loader, complete, sh->raw_arg);
}

/* The image follows the command line as raw bytes on the same stream. */
static int cmd_insmod(kw_shell_t *sh, int argc, char **argv)
{
    uint32_t size, arg = 0;
    if (argc < 2 || argc > 3 || !parse_u32(argv[1], &size) ||
        size < sizeof(kw_mod_header_t) || (argc == 3 && !parse_u32(argv[2], &arg)))
        return usage(sh, "insmod <file size in bytes> [app argument]");
    kw_mod_load_begin(&sh->loader);
    sh->raw_arg = (void *)(uintptr_t)arg;
    kw_shell_receive(sh, size, insmod_write, insmod_end, sh);
    return KW_OK;
}

static const kw_shell_cmd_t builtins[] = {
    { "help",    "list commands",                              cmd_help,    NULL },
    { "ps",      "list threads",                               cmd_ps,      NULL },
    { "cores",   "show CPU cores",                             cmd_cores,   NULL },
    { "kill",    "<thread>  terminate a thread",               cmd_kill,    NULL },
    { "suspend", "<thread>  stop a thread",                    cmd_suspend, NULL },
    { "resume",  "<thread>  let a suspended thread run",       cmd_resume,  NULL },
    { "prio",    "<thread> <n>  set priority (0 = highest)",   cmd_prio,    NULL },
    { "taskset", "<thread> <mask>  set allowed cores",         cmd_taskset, NULL },
    { "uptime",  "time since boot",                            cmd_uptime,  NULL },
    { "lsmod",   "list loaded modules",                        cmd_lsmod,   NULL },
    { "insmod",  "<size> [arg]  load a module or run an app",  cmd_insmod,  NULL },
    { "rmmod",   "<module>  unload a module / stop an app",    cmd_rmmod,   NULL },
    { "echo",    "print the arguments",                        cmd_echo,    NULL },
};
#define NBUILTIN (sizeof(builtins) / sizeof(builtins[0]))

static int cmd_help(kw_shell_t *sh, int argc, char **argv)
{
    uint32_t i, n = 0;
    (void)argc;
    (void)argv;
    for (i = 0; i < NBUILTIN; i++)
        kw_shell_printf(sh, "  %-8s %s\n", builtins[i].name, builtins[i].help);
    /* Registered commands can change under us: read one entry per lock hold. */
    for (;;) {
        const char *name = NULL, *help = NULL;
        kw_shell_cmd_t *c;
        uint32_t key = kw_spin_lock(&cmd_lock);
        for (c = extra_cmds, i = 0; c && i < n; c = c->next, i++) { }
        if (c) {
            name = c->name;
            help = c->help;
        }
        kw_spin_unlock(&cmd_lock, key);
        if (!name)
            break;
        kw_shell_printf(sh, "  %-8s %s\n", name, help ? help : "");
        n++;
    }
    return KW_OK;
}

/* ---- command registry -------------------------------------------------- */
int kw_shell_register(kw_shell_cmd_t *cmd)
{
    uint32_t key;
    kw_shell_cmd_t **pp;

    if (!cmd || !cmd->name || !cmd->fn)
        return KW_EINVAL;
    key = kw_spin_lock(&cmd_lock);
    for (pp = &extra_cmds; *pp; pp = &(*pp)->next) { }   /* keep order */
    cmd->next = NULL;
    *pp = cmd;
    kw_spin_unlock(&cmd_lock, key);
    return KW_OK;
}

int kw_shell_unregister(kw_shell_cmd_t *cmd)
{
    uint32_t key = kw_spin_lock(&cmd_lock);
    kw_shell_cmd_t **pp = &extra_cmds;
    int r = KW_EINVAL;

    while (*pp && *pp != cmd)
        pp = &(*pp)->next;
    if (*pp) {
        *pp = cmd->next;
        r = KW_OK;
    }
    kw_spin_unlock(&cmd_lock, key);
    return r;
}

static kw_shell_fn lookup(const char *name)
{
    kw_shell_fn fn = NULL;
    kw_shell_cmd_t *c;
    uint32_t i, key;

    for (i = 0; i < NBUILTIN; i++)
        if (strcmp(builtins[i].name, name) == 0)
            return builtins[i].fn;
    key = kw_spin_lock(&cmd_lock);
    for (c = extra_cmds; c; c = c->next)
        if (strcmp(c->name, name) == 0) {
            fn = c->fn;
            break;
        }
    kw_spin_unlock(&cmd_lock, key);
    return fn;
}

/* ---- line handling ----------------------------------------------------- */
int kw_shell_exec(kw_shell_t *sh, char *line)
{
    char *argv[KW_CFG_SHELL_ARGS];
    int argc = 0;
    kw_shell_fn fn;

    while (*line) {
        while (*line == ' ' || *line == '\t')
            *line++ = 0;
        if (!*line)
            break;
        if (argc == KW_CFG_SHELL_ARGS) {
            kw_shell_puts(sh, "too many arguments\n");
            return KW_EINVAL;
        }
        argv[argc++] = line;
        while (*line && *line != ' ' && *line != '\t')
            line++;
    }
    if (!argc)
        return KW_OK;
    fn = lookup(argv[0]);
    if (!fn) {
        kw_shell_printf(sh, "%s: command not found (try 'help')\n", argv[0]);
        return KW_EINVAL;
    }
    return fn(sh, argc, argv);
}

#if KW_CFG_SHELL_HISTORY > 0
static void redraw(kw_shell_t *sh)
{
    kw_shell_puts(sh, "\r" PROMPT);
    sh->line[sh->len] = 0;
    kw_shell_puts(sh, sh->line);
    kw_shell_puts(sh, "\x1b[K");            /* erase to end of line */
}

static void history_add(kw_shell_t *sh)
{
    if (sh->hist_count && strcmp(sh->history[0], sh->line) == 0)
        return;
#if KW_CFG_SHELL_HISTORY > 1
    memmove(sh->history[1], sh->history[0],
            (KW_CFG_SHELL_HISTORY - 1) * KW_CFG_SHELL_LINE);
#endif
    strcpy(sh->history[0], sh->line);
    if (sh->hist_count < KW_CFG_SHELL_HISTORY)
        sh->hist_count++;
}

static void history_show(kw_shell_t *sh, int older)
{
    if (older && sh->hist_pos < sh->hist_count)
        sh->hist_pos++;
    else if (!older && sh->hist_pos > 0)
        sh->hist_pos--;
    else
        return;
    if (sh->hist_pos)
        strcpy(sh->line, sh->history[sh->hist_pos - 1]);
    else
        sh->line[0] = 0;
    sh->len = (uint16_t)strlen(sh->line);
    redraw(sh);
}
#endif

static void run_line(kw_shell_t *sh)
{
    sh->line[sh->len] = 0;
    if (sh->echo)
        out(sh, '\n');
#if KW_CFG_SHELL_HISTORY > 0
    if (sh->len)
        history_add(sh);
    sh->hist_pos = 0;
#endif
    (void)kw_shell_exec(sh, sh->line);
    sh->len = 0;
    if (!sh->raw_left)
        kw_shell_puts(sh, PROMPT);
}

void kw_shell_receive(kw_shell_t *sh, uint32_t size,
                      int (*write)(void *ctx, const void *data, uint32_t len),
                      int (*end)(void *ctx, int complete), void *ctx)
{
    sh->raw_write = write;
    sh->raw_end = end;
    sh->raw_ctx = ctx;
    sh->raw_left = size;
    kw_shell_printf(sh, "send %u bytes\n", size);
}

/* A binary payload is arriving: every byte belongs to it. */
static void raw_byte(kw_shell_t *sh, char c)
{
    (void)sh->raw_write(sh->raw_ctx, &c, 1);
    if (--sh->raw_left == 0) {
        (void)report(sh, sh->raw_end(sh->raw_ctx, 1));
        kw_shell_puts(sh, PROMPT);
    }
}

static void raw_abort(kw_shell_t *sh)
{
    sh->raw_left = 0;
    (void)sh->raw_end(sh->raw_ctx, 0);
    kw_shell_puts(sh, "error: transfer timed out\n" PROMPT);
}

void kw_shell_feed(kw_shell_t *sh, char c)
{
    if (sh->raw_left) {
        raw_byte(sh, c);
        return;
    }
    if (sh->esc) {                          /* ESC [ A / ESC [ B */
        if (sh->esc == 1 && c == '[') {
            sh->esc = 2;
            return;
        }
#if KW_CFG_SHELL_HISTORY > 0
        if (sh->esc == 2 && (c == 'A' || c == 'B'))
            history_show(sh, c == 'A');
#endif
        sh->esc = 0;
        return;
    }
    if (c == '\n' && sh->last_cr) {         /* CR LF counts once */
        sh->last_cr = 0;
        return;
    }
    sh->last_cr = (c == '\r');
    switch (c) {
    case '\r':
    case '\n':
        run_line(sh);
        break;
    case 0x1b:
        sh->esc = 1;
        break;
    case 0x08:
    case 0x7f:
        if (sh->len) {
            sh->len--;
            if (sh->echo)
                kw_shell_puts(sh, "\b \b");
        }
        break;
    case 0x03:                              /* Ctrl-C: drop the line */
        sh->len = 0;
        kw_shell_puts(sh, "^C\n" PROMPT);
        break;
    default:
        if (c >= 0x20 && c < 0x7f && sh->len < KW_CFG_SHELL_LINE - 1) {
            sh->line[sh->len++] = c;
            if (sh->echo)
                out(sh, c);
        }
        break;
    }
}

void kw_shell_init(kw_shell_t *sh, const kw_shell_io_t *io)
{
    memset(sh, 0, sizeof(*sh));
    sh->io = *io;
    sh->echo = 1;
    kw_shell_puts(sh, "\nkw-rtos shell. Type 'help'.\n" PROMPT);
}

static void shell_main(void *arg)
{
    kw_shell_t *sh = (kw_shell_t *)arg;
    for (;;) {
        int c = sh->io.getc(sh->io.ctx, sh->raw_left ? RAW_TIMEOUT : KW_FOREVER);
        if (c >= 0)
            kw_shell_feed(sh, (char)c);
        else if (sh->raw_left)
            raw_abort(sh);
    }
}

int kw_shell_start(kw_shell_t *sh, void *stack, uint32_t stack_size, uint8_t prio)
{
    if (!sh->io.getc || !sh->io.putc)
        return KW_EINVAL;
    return kw_thread_create(&sh->thread, "shell", shell_main, sh, stack,
                            stack_size, prio, KW_AFFINITY_ANY);
}
