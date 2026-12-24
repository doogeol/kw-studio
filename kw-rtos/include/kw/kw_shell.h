/* kw-rtos micro shell: a small command line over any character stream
 * (UART, USB CDC, RTT, telnet...). Built-in commands inspect and control
 * threads, cores and loadable modules; firmware and modules can add their
 * own. */
#ifndef KW_SHELL_H
#define KW_SHELL_H

#include "kw/kw.h"
#include "kw/kw_module.h"

#ifdef __cplusplus
extern "C" {
#endif

struct kw_shell;
/* Handler of a command, in the thread of the shell. argv[0] is the name of the command. It prints its own
 * messages and returns KW_OK or a negative KW_E... value, which kw_shell_exec() hands on. */
typedef int (*kw_shell_fn)(struct kw_shell *sh, int argc, char **argv);

/* A command. Declare it static and register it; a module must unregister
 * its commands in exit(). */
typedef struct kw_shell_cmd {
    const char *name;
    const char *help;
    kw_shell_fn fn;
    struct kw_shell_cmd *next;      /* kernel use */
} kw_shell_cmd_t;

/* The character stream of a shell. */
typedef struct kw_shell_io {
    /* Next input byte, or negative on timeout. Blocks up to `timeout` ticks. */
    int (*getc)(void *ctx, uint32_t timeout);   /* used by kw_shell_start() only */
    void (*putc)(void *ctx, char c);
    void *ctx;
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
    void *raw_arg;
    kw_mod_loader_t loader;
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
/* Or drive it yourself: hand it input one byte at a time (thread context). */
void kw_shell_feed(kw_shell_t *sh, char c);
/* Run one command line directly, in thread context. `line` is changed: the words are cut apart in place. Returns the
 * command's result; KW_EINVAL for more than KW_CFG_SHELL_ARGS words. */
int kw_shell_exec(kw_shell_t *sh, char *line);

/* For commands that take a binary payload (like insmod): the next `size`
 * input bytes are not interpreted but handed to write(); then end(ctx, 1)
 * is called and its result printed. If the sender stops for 3 seconds,
 * end(ctx, 0) is called instead. Call this from a command handler. */
void kw_shell_receive(kw_shell_t *sh, uint32_t size,
                      int (*write)(void *ctx, const void *data, uint32_t len),
                      int (*end)(void *ctx, int complete), void *ctx);

/* Add / remove a command (shared by all shells). Any context. KW_EINVAL without name or handler, or if the command to
 * remove is not registered. */
int kw_shell_register(kw_shell_cmd_t *cmd);
int kw_shell_unregister(kw_shell_cmd_t *cmd);

/* Output for command handlers, in the thread of the shell; a line feed is sent as CR LF. kw_shell_printf() takes the
 * conversions of kw_vfmt() (kw/fmt.h), hands every character to io->putc() before it returns and needs about 200 bytes
 * of stack besides putc(). kw_shell_puts() sends `s` as it is. */
void kw_shell_printf(kw_shell_t *sh, const char *fmt, ...);
void kw_shell_puts(kw_shell_t *sh, const char *s);

#ifdef __cplusplus
}
#endif
#endif /* KW_SHELL_H */
