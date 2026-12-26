/* kw-rtos micro shell: a small command line over any character stream
 * (UART, USB CDC, RTT, telnet...). Built-in commands inspect and control
 * threads and cores; firmware and modules can add their own. The commands for
 * loadable modules come with kw_mod_shell_init() (kw/kw_module.h). */
#ifndef KW_SHELL_H
#define KW_SHELL_H

#include <kw/kw.h>

#ifdef __cplusplus
extern "C" {
#endif

struct kw_shell;
/* Handler of a command, in the thread of the shell. argv[0] is the name of the command. It prints its own
 * messages and returns KW_OK or a negative KW_E... value, which kw_shell_exec() hands on. */
typedef int (*kw_shell_fn)(struct kw_shell *sh, int argc, char **argv);

/* A command. Declare it static and register it; a module unregisters its commands in exit(). While a command of a module
 * runs, the module cannot be unloaded. */
typedef struct kw_shell_cmd {
    const char *name;
    const char *help;
    kw_shell_fn fn;
    struct kw_shell_cmd *next;      /* private */
} kw_shell_cmd_t;

/* 1: a stream has the member `write`. Only what sends lines for programs needs it. */
#define KW_SHELL_WRITE (KW_CFG_DIAG_SHELL || KW_CFG_XFER)

/* The character stream of a shell. Members that a caller does not know must be 0: start from an initializer. */
typedef struct kw_shell_io {
    /* Next input byte, or negative on timeout. Blocks up to `timeout` ticks. */
    int (*getc)(void *ctx, uint32_t timeout);   /* used by kw_shell_start() and kw_shell_receive_step() only */
    void (*putc)(void *ctx, char c);
    void *ctx;
#if KW_SHELL_WRITE
    /* Optional, else NULL: `len` bytes as they are, in one piece that no other output cuts. May block. */
    void (*write)(void *ctx, const char *text, uint32_t len);
#endif
#if KW_CFG_UPDATE_SHELL
    /* Optional, else NULL: like getc, but up to `len` bytes, as many as wait. Returns how many, at least 1, or negative on
     * timeout. kw_shell_start() takes a binary transfer with it: a stream without flow control loses bytes when every one of them
     * passes the updater alone. */
    int (*read)(void *ctx, void *buf, uint32_t len, uint32_t timeout);
#endif
} kw_shell_io_t;

/* One shell, supplied by the caller. The fields are private. */
typedef struct kw_shell {
    kw_shell_io_t io;
    kw_thread_t thread;
    char line[KW_CFG_SHELL_LINE];
    uint16_t len;
    uint8_t esc, last_cr, echo;
    uint32_t raw_left;              /* bytes of a binary transfer still expected */
    int (*raw_write)(void *ctx, const void *data, uint32_t len);
    int (*raw_end)(void *ctx, int complete);
    void *raw_ctx;
#if KW_CFG_XFER
    int raw_result;                 /* the first error of the transfer, else what its end() returned */
    uint8_t running;                /* a handler is running: the prompt comes after it */
#endif
#if KW_CFG_SHELL_HISTORY > 0
    char history[KW_CFG_SHELL_HISTORY][KW_CFG_SHELL_LINE];
    uint8_t hist_count, hist_pos;
#endif
    kw_thread_info_t threads[KW_CFG_SHELL_THREADS];
} kw_shell_t;

/* Prepare a shell and print the prompt. `io` is copied. Thread context, or before the kernel starts if io->putc()
 * allows it. */
void kw_shell_init(kw_shell_t *sh, const kw_shell_io_t *io);
/* Run it in its own thread (reads with io->getc). Returns KW_OK, KW_EINVAL without getc or putc, or the error of
 * kw_thread_create(). */
int kw_shell_start(kw_shell_t *sh, void *stack, uint32_t stack_size, uint8_t prio);
/* Or drive it yourself: hand it input one byte at a time. Thread context. A line feed runs the command. Before the next
 * prompt programs that have ended are released (kw_mod_reap()), which may take KW_CFG_MOD_KILL_WAIT_MS for each. */
void kw_shell_feed(kw_shell_t *sh, char c);
/* Run one command line directly, in thread context. `line` is changed: the words are cut apart in place. Returns the
 * command's result; KW_EINVAL for more than KW_CFG_SHELL_ARGS words. A command that receives a binary payload
 * (kw_shell_receive()) may use the words until the transfer has ended: `line` must stay valid until then. */
int kw_shell_exec(kw_shell_t *sh, char *line);

/* For commands that take a binary payload (like insmod): the next `size`
 * input bytes are not interpreted but handed to write(); then end(ctx, 1)
 * is called and its result printed. If the sender stops for 3 seconds,
 * end(ctx, 0) is called instead. Call this from a command handler. */
void kw_shell_receive(kw_shell_t *sh, uint32_t size,
                      int (*write)(void *ctx, const void *data, uint32_t len),
                      int (*end)(void *ctx, int complete), void *ctx);

/* Bytes that the running transfer still expects; 0: none is running. A handler that has started a command with
 * kw_shell_exec(), on a line of its own, hands the bytes to kw_shell_feed() while this is not 0. The thread of the shell. */
static inline uint32_t kw_shell_receive_pending(const kw_shell_t *sh) { return sh->raw_left; }
#if KW_CFG_XFER
/* How the last transfer went: the first error that write() returned, else what end() returned; KW_OK before the first byte.
 * The shell itself prints the result of end() and does not look at that of write(). The thread of the shell. */
static inline int kw_shell_receive_result(const kw_shell_t *sh) { return sh->raw_result; }
/* Ends the running transfer at once, as 3 seconds of silence do: end(ctx, 0) is called. For a handler that feeds a transfer and
 * gives up: bytes that come later would else be data. Nothing happens if none is running. The thread of the shell. */
void kw_shell_receive_abort(kw_shell_t *sh);
#endif

#if KW_CFG_UPDATE_SHELL
/* The same for a sender that waits for a prompt before every part, because the command needs time in between, for example to
 * erase a flash. Drops the input that has come so far, until io->getc() has had nothing for 20 ms: the end of the command line,
 * and whatever was sent too early. Then prints ">size" and a line feed. Call it from a command handler, and from `end` for the
 * next part: the result of that call of `end` is not printed then. Without io->getc whoever calls kw_shell_feed() has to
 * drop that input. */
void kw_shell_receive_step(kw_shell_t *sh, uint32_t size,
                           int (*write)(void *ctx, const void *data, uint32_t len),
                           int (*end)(void *ctx, int complete), void *ctx);
#endif

/* Add a command, for all shells. KW_OK; KW_EINVAL without name or handler; KW_EEXIST: this object is registered already,
 * or its name is taken by another command, built-in ones included. Any context. */
int kw_shell_register(kw_shell_cmd_t *cmd);
/* Remove a command. KW_OK, or KW_EINVAL if it is not registered. A handler that is running goes on. Any context. */
int kw_shell_unregister(kw_shell_cmd_t *cmd);
#if KW_CFG_MODULES
/* Remove every registered command whose object or handler lies in [lo, hi). For the module loader. Any context. */
void kw_shell_purge(uintptr_t lo, uintptr_t hi);
#endif

/* Output for command handlers, in the thread of the shell; a line feed is sent as CR LF. kw_shell_printf() takes the
 * conversions of kw_vfmt() (kw/fmt.h), hands every character to io->putc() before it returns and needs about 200 bytes
 * of stack besides putc(). kw_shell_puts() sends `s` as it is. */
void kw_shell_printf(kw_shell_t *sh, const char *fmt, ...);
void kw_shell_puts(kw_shell_t *sh, const char *s);
/* Sends `len` bytes as they are, a line feed without a carriage return, for lines that programs read: in one call of
 * io->write where the stream has one, so that no other output lands inside, else through io->putc(). */
void kw_shell_write(kw_shell_t *sh, const char *text, uint32_t len);

#ifdef __cplusplus
}
#endif
#endif /* KW_SHELL_H */
