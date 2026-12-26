/* kw-rtos micro shell. Built only on public kernel and module APIs. The commands for modules are in
 * subsys/module/kw_module_shell.c. */
#include <stdarg.h>
#include <string.h>
#include <kw/fmt.h>
#include <kw/kw_shell.h>
#include <kw/kw_export.h>
#if KW_CFG_MODULES
#include <kw/kw_module.h>           /* kw_mod_ref(), kw_mod_reap() */
#endif

#define PROMPT "kw> "
#define RAW_TIMEOUT KW_MS(3000)     /* silence that aborts a module transfer */
#define STEP_SILENCE KW_MS(20)      /* longer than between two characters of a sender, or the packets of a USB adapter */

static kw_shell_cmd_t *extra_cmds;
static kw_spinlock_t cmd_lock;

KW_EXPORT_HEADER(shell, "kw/kw_shell.h");
KW_EXPORT_RULE(shell, "const " KW_EXPORT_CODES);
KW_EXPORT_RULE(shell, "opaque kw_shell");       /* its size follows the options of the shell */

/* ---- output ------------------------------------------------------------ */
/* Every line feed goes out as CR LF. */
static void out(kw_shell_t *sh, const char *s, uint32_t len)
{
    for (; len; len--, s++) {
        if (*s == '\n')
            sh->io.putc(sh->io.ctx, '\r');
        sh->io.putc(sh->io.ctx, *s);
    }
}

void kw_shell_puts(kw_shell_t *sh, const char *s)
{
    out(sh, s, (uint32_t)strlen(s));
}
KW_EXPORT(shell, kw_shell_puts);

void kw_shell_write(kw_shell_t *sh, const char *text, uint32_t len)
{
#if KW_SHELL_WRITE
    if (sh->io.write) {
        sh->io.write(sh->io.ctx, text, len);
        return;
    }
#endif
    for (; len; len--)
        sh->io.putc(sh->io.ctx, *text++);
}

static int flush_fmt(struct kw_fmt_out *o)
{
    out((kw_shell_t *)o->ctx, o->buf, o->len);
    o->len = 0;
    return 0;
}

void kw_shell_printf(kw_shell_t *sh, const char *fmt, ...)
{
    char buf[32];
    struct kw_fmt_out o = { buf, 0, sizeof(buf), flush_fmt, sh };
    va_list ap;

    va_start(ap, fmt);
    (void)kw_vfmt(&o, fmt, ap);
    va_end(ap);
}
KW_EXPORT(shell, kw_shell_printf);

/* ---- helpers ----------------------------------------------------------- */
static int report(kw_shell_t *sh, int r)
{
    if (r == KW_OK)
        kw_shell_puts(sh, "ok\n");
    else
        kw_shell_printf(sh, "error: %s (%d)\n", kw_err_text(r), r);
    return r;
}

static int usage(kw_shell_t *sh, const char *text)
{
    kw_shell_printf(sh, "usage: %s\n", text);
    return KW_EINVAL;
}

/* Decimal or 0x-hex. Returns 0 if `s` is not a number or does not fit 32 bits. */
static int parse_u32(const char *s, uint32_t *out_v)
{
    uint32_t v = 0, base = 10, most = 0xFFFFFFFFu / 10u;

    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        most = 0xFFFFFFFFu / 16u;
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
        if (v > most || v * base > 0xFFFFFFFFu - d)
            return 0;
        v = v * base + d;
    }
    *out_v = v;
    return 1;
}

#if KW_CFG_MODULES
/* A command or a thread may live in a loadable module, which must not go while the shell uses it. Lock order: cmd_lock,
 * then that of the module registry. Returns 0 if the module is going: what lives in it then counts as gone. */
static int pin(const void *obj, const void **pinned)
{
    int r = kw_mod_ref(obj, 1);

    *pinned = r == KW_OK ? obj : NULL;      /* KW_EINVAL: it belongs to the firmware */
    return r != KW_EBUSY;
}

static void unpin(const void *pinned)
{
    if (pinned)
        (void)kw_mod_ref(pinned, -1);
}
#else
#define pin(obj, pinned) ((void)(obj), *(pinned) = NULL, 1)
#define unpin(pinned)    ((void)(pinned))
#endif

static void prompt(kw_shell_t *sh)
{
#if KW_CFG_MODULES
    kw_mod_reap();                          /* programs that ended in the background */
#endif
    kw_shell_puts(sh, PROMPT);
}

/* A thread by name or by the ID that `ps` prints. Only threads the kernel
 * currently lists are returned, so a stale or mistyped ID is never used. */
static kw_thread_t *look_up_thread(kw_shell_t *sh, const char *arg)
{
    uint32_t n = kw_thread_list(sh->threads, KW_CFG_SHELL_THREADS), i, id = 0;
    int is_num;
    char hex[12] = "0x";

    for (i = 0; i < n; i++)
        if (strcmp(sh->threads[i].name, arg) == 0)
            return (kw_thread_t *)(uintptr_t)sh->threads[i].thread;
    strncpy(hex + 2, arg, sizeof(hex) - 3);     /* IDs are typed without 0x */
    hex[sizeof(hex) - 1] = 0;
    is_num = strlen(arg) <= 8u && parse_u32(hex, &id);          /* a longer one was cut: it would name another thread */
    for (i = 0; is_num && i < n; i++)
        if ((uint32_t)(uintptr_t)sh->threads[i].thread == id)
            return (kw_thread_t *)(uintptr_t)sh->threads[i].thread;
    return NULL;
}

/* The same with a message, and with the module that owns the thread pinned: unpin(*pinned) after the operation. The second
 * look shows that the thread still existed when the pin was taken. */
static kw_thread_t *find_thread(kw_shell_t *sh, const char *arg, const void **pinned)
{
    kw_thread_t *t = look_up_thread(sh, arg);

    *pinned = NULL;
    if (t && pin(t, pinned) && look_up_thread(sh, arg) == t)
        return t;
    unpin(*pinned);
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
                        t->name[0] ? t->name : "?", state[t->state < 7 ? t->state : 0],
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
    uint32_t c;

    (void)argc;
    (void)argv;
    kw_shell_puts(sh, "CPU STATE   RUNNING      WAITING SWITCHES IDLE%\n");
    for (c = 0; c < KW_CFG_NUM_CORES; c++) {
        kw_core_info_t ci;
        kw_tick_t now;

        (void)kw_core_get_info(c, &ci);
        now = kw_tick_get();                /* after the idle ticks: a line takes ticks to print, and none may pass 100 % */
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
    const void *pinned;
    kw_thread_t *t;
    int r;

    if (argc != 2)
        return usage(sh, text);
    t = find_thread(sh, argv[1], &pinned);
    if (!t)
        return KW_EINVAL;
    r = report(sh, op(t));
    unpin(pinned);
    return r;
}

/* A mutex of a thread that is killed stays locked for ever, so a thread that holds one is refused. */
static int cmd_kill(kw_shell_t *sh, int argc, char **argv)
{
    const void *pinned;
    kw_thread_t *t;
    int r = KW_OK;

    if (argc != 2)
        return usage(sh, "kill <thread>");
    t = find_thread(sh, argv[1], &pinned);
    if (!t)
        return KW_EINVAL;
    if (t->mutexes) {
        r = KW_EBUSY;
        kw_shell_printf(sh, "error: %s holds a mutex (%d)\n", argv[1], r);
#if KW_CFG_MODULES
    } else if (t != kw_thread_self()) {
        /* Not kw_thread_abort(): the thread may take a mutex right now, on another core. The scan of the one byte at its
         * address ends it then as soon as it has given the mutex back. */
        (void)kw_thread_scan_range((uintptr_t)t, (uintptr_t)t + 1u, 1u);
        (void)report(sh, r);
#endif
    } else {
        unpin(pinned);                      /* a shell that ends itself does not come back */
        return report(sh, kw_thread_abort(t));
    }
    unpin(pinned);
    return r;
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
    const void *pinned;
    kw_thread_t *t;
    uint32_t p;
    int r;

    if (argc != 3 || !parse_u32(argv[2], &p) || p > 255)
        return usage(sh, "prio <thread> <0..lowest>");
    t = find_thread(sh, argv[1], &pinned);
    if (!t)
        return KW_EINVAL;
    r = report(sh, kw_thread_set_priority(t, (uint8_t)p));
    unpin(pinned);
    return r;
}

static int cmd_taskset(kw_shell_t *sh, int argc, char **argv)
{
    const void *pinned;
    kw_thread_t *t;
    uint32_t mask;
    int r;

    if (argc != 3 || !parse_u32(argv[2], &mask))
        return usage(sh, "taskset <thread> <core mask, e.g. 0x3>");
    t = find_thread(sh, argv[1], &pinned);
    if (!t)
        return KW_EINVAL;
    r = report(sh, kw_thread_set_affinity(t, mask));
    unpin(pinned);
    return r;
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
    kw_shell_puts(sh, "\n");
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
    /* Registered commands can change meanwhile: one entry per lock hold, pinned while its texts are printed. */
    for (;;) {
        const void *pinned = NULL;
        kw_shell_cmd_t *c;
        uint32_t key = kw_spin_lock(&cmd_lock);
        int there;

        for (c = extra_cmds, i = 0; c && i < n; c = c->next, i++) { }
        there = c && pin(c, &pinned);
        kw_spin_unlock(&cmd_lock, key);
        if (!c)
            break;
        if (there)
            kw_shell_printf(sh, "  %-8s %s\n", c->name, c->help ? c->help : "");
        unpin(pinned);
        n++;
    }
    return KW_OK;
}

/* ---- command registry -------------------------------------------------- */
int kw_shell_register(kw_shell_cmd_t *cmd)
{
    uint32_t key, i;
    kw_shell_cmd_t **pp;

    if (!cmd || !cmd->name || !cmd->fn)
        return KW_EINVAL;
    for (i = 0; i < NBUILTIN; i++)
        if (strcmp(builtins[i].name, cmd->name) == 0)
            return KW_EEXIST;
    key = kw_spin_lock(&cmd_lock);
    for (pp = &extra_cmds; *pp; pp = &(*pp)->next)          /* keep order */
        if (*pp == cmd || strcmp((*pp)->name, cmd->name) == 0) {
            kw_spin_unlock(&cmd_lock, key);     /* a node that is linked twice would close the list to a ring */
            return KW_EEXIST;
        }
    cmd->next = NULL;
    *pp = cmd;
    kw_spin_unlock(&cmd_lock, key);
    return KW_OK;
}
KW_EXPORT(shell, kw_shell_register);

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
KW_EXPORT(shell, kw_shell_unregister);

#if KW_CFG_MODULES
void kw_shell_purge(uintptr_t lo, uintptr_t hi)
{
    uint32_t key = kw_spin_lock(&cmd_lock);
    kw_shell_cmd_t **pp = &extra_cmds;

    while (*pp) {
        if ((uintptr_t)*pp - lo < hi - lo || (uintptr_t)(*pp)->fn - lo < hi - lo)
            *pp = (*pp)->next;
        else
            pp = &(*pp)->next;
    }
    kw_spin_unlock(&cmd_lock, key);
}
#endif

/* The handler of a command, or NULL. A command that lives in a module comes back pinned: unpin(*pinned) when the handler
 * has returned. */
static kw_shell_fn lookup(const char *name, const void **pinned)
{
    kw_shell_fn fn = NULL;
    kw_shell_cmd_t *c;
    uint32_t i, key;

    *pinned = NULL;
    for (i = 0; i < NBUILTIN; i++)
        if (strcmp(builtins[i].name, name) == 0)
            return builtins[i].fn;
    key = kw_spin_lock(&cmd_lock);
    for (c = extra_cmds; c; c = c->next)
        if (strcmp(c->name, name) == 0) {
            if (pin(c, pinned))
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
    const void *pinned;
    int argc = 0, r;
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
    fn = lookup(argv[0], &pinned);
    if (!fn) {
        kw_shell_printf(sh, "%s: command not found (try 'help')\n", argv[0]);
        return KW_EINVAL;
    }
#if KW_CFG_XFER
    {
        uint8_t outer = sh->running;            /* a handler may run a command of its own */

        sh->running = 1;
        r = fn(sh, argc, argv);
        sh->running = outer;
    }
#else
    r = fn(sh, argc, argv);
#endif
    unpin(pinned);
    return r;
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
        kw_shell_puts(sh, "\n");
#if KW_CFG_SHELL_HISTORY > 0
    if (sh->len)
        history_add(sh);
    sh->hist_pos = 0;
#endif
    (void)kw_shell_exec(sh, sh->line);
    sh->len = 0;
    if (!sh->raw_left)
        prompt(sh);
}

/* What the transfer results in: the first error stays. */
static void raw_note(kw_shell_t *sh, int r)
{
#if KW_CFG_XFER
    if (sh->raw_result >= 0)
        sh->raw_result = r;
#else
    (void)sh;
    (void)r;
#endif
}

static void raw_begin(kw_shell_t *sh)
{
#if KW_CFG_XFER
    sh->raw_result = KW_OK;
#else
    (void)sh;
#endif
}

/* The prompt after a transfer, unless a handler feeds it (kw_shell_receive_pending()): the shell prints one behind that. */
static void raw_prompt(kw_shell_t *sh)
{
#if KW_CFG_XFER
    if (sh->running)
        return;
#endif
    prompt(sh);
}

#if KW_CFG_UPDATE_SHELL
void kw_shell_receive_step(kw_shell_t *sh, uint32_t size,
                           int (*write)(void *ctx, const void *data, uint32_t len),
                           int (*end)(void *ctx, int complete), void *ctx)
{
    if (sh->io.getc)
        while (sh->io.getc(sh->io.ctx, STEP_SILENCE) >= 0) { }
    sh->raw_write = write;
    sh->raw_end = end;
    sh->raw_ctx = ctx;
    sh->raw_left = size;
    raw_begin(sh);
    kw_shell_printf(sh, ">%u\n", size);
}
#endif

void kw_shell_receive(kw_shell_t *sh, uint32_t size,
                      int (*write)(void *ctx, const void *data, uint32_t len),
                      int (*end)(void *ctx, int complete), void *ctx)
{
    sh->raw_write = write;
    sh->raw_end = end;
    sh->raw_ctx = ctx;
    sh->raw_left = size;
    raw_begin(sh);
    kw_shell_printf(sh, "send %u bytes\n", size);
}

/* A binary payload is arriving: every byte belongs to it. n is at most raw_left. */
static void raw_bytes(kw_shell_t *sh, const void *data, uint32_t n)
{
    raw_note(sh, sh->raw_write(sh->raw_ctx, data, n));
    sh->raw_left -= n;
    if (sh->raw_left == 0) {
        int r = sh->raw_end(sh->raw_ctx, 1);

#if KW_CFG_UPDATE_SHELL
        if (sh->raw_left)
            return;                         /* that was a part: kw_shell_receive_step() */
#endif
        raw_note(sh, r);
        (void)report(sh, r);
        raw_prompt(sh);
    }
}

static void raw_abort(kw_shell_t *sh)
{
    sh->raw_left = 0;
    (void)sh->raw_end(sh->raw_ctx, 0);
    raw_note(sh, KW_ETIMEOUT);
    kw_shell_puts(sh, "error: transfer timed out\n");
    raw_prompt(sh);
}

#if KW_CFG_XFER
void kw_shell_receive_abort(kw_shell_t *sh)
{
    if (sh->raw_left)
        raw_abort(sh);
}
#endif

void kw_shell_feed(kw_shell_t *sh, char c)
{
    if (sh->raw_left) {
        raw_bytes(sh, &c, 1);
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
        kw_shell_puts(sh, "^C\n");
        prompt(sh);
        break;
    default:
        if (c >= 0x20 && c < 0x7f && sh->len < KW_CFG_SHELL_LINE - 1) {
            sh->line[sh->len++] = c;
            if (sh->echo)
                out(sh, &c, 1);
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
        int c;
#if KW_CFG_UPDATE_SHELL
        if (sh->raw_left && sh->io.read) {
            char part[32];

            c = sh->io.read(sh->io.ctx, part, sh->raw_left < sizeof part ? sh->raw_left : sizeof part, RAW_TIMEOUT);
            if (c > 0)
                raw_bytes(sh, part, (uint32_t)c);
            else
                raw_abort(sh);
            continue;
        }
#endif
        c = sh->io.getc(sh->io.ctx, sh->raw_left ? RAW_TIMEOUT : KW_FOREVER);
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
