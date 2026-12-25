/* A shell with a few commands for the test of the simulator's runner (tests/emu/test_runner.py). */
#include "../test_host.h"
#include <kw/boot.h>
#include <kw/console.h>
#include <kw/counters.h>
#include <kw/crc.h>
#include <kw/diag.h>
#include <kw/kw_shell.h>
#include <kw/log.h>
#include <kw/mline.h>
#include <kw/serial_shell.h>

static kw_shell_t shell;
static uint32_t shell_stack[384];
static KW_NOINIT uint32_t starts;           /* survives a warm reset */
static uint32_t rx_crc, rx_len;

KW_COUNTER(starts_asked);
KW_COUNTER(bytes_taken);

static uint32_t number_of(const char *s)
{
    uint32_t v = 0;

    while (*s >= '0' && *s <= '9')
        v = v * 10u + (uint32_t)(*s++ - '0');
    return v;
}

/* quit N: ends the run with this exit code. */
static int cmd_quit(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    test_exit(argc > 1 ? number_of(argv[1]) : 0u);
}

/* starts: how often this RAM has seen a start, as a machine line. */
static int cmd_starts(kw_shell_t *sh, int argc, char **argv)
{
    struct kw_mline m;

    (void)argc;
    (void)argv;
    KW_COUNT(starts_asked);
    kw_mline_begin(&m, 'Z');
    kw_mline_hex(&m, starts & 0xFFFFu);
    kw_mline_hex(&m, kw_boot_info() != NULL ? kw_boot_info()->reset : 0xFFu);
    kw_mline_str(&m, "one\ntwo", 7);
    kw_shell_write(sh, m.buf, kw_mline_end(&m));
    return KW_OK;
}

static int take_write(void *ctx, const void *data, uint32_t len)
{
    (void)ctx;
    rx_crc = kw_crc32(rx_crc, data, len);
    rx_len += len;
    KW_COUNT(bytes_taken);          /* the shell hands on one at a time */
    return KW_OK;
}

static int take_end(void *ctx, int complete)
{
    kw_shell_printf(ctx, "%u bytes, crc %08x\n", rx_len, rx_crc);
    return complete ? KW_OK : KW_ETIMEOUT;
}

/* take N: receives N bytes of any value. */
static int cmd_take(kw_shell_t *sh, int argc, char **argv)
{
    rx_crc = rx_len = 0;
    if (argc < 2 || number_of(argv[1]) == 0u)
        return KW_EINVAL;
    kw_shell_receive(sh, number_of(argv[1]), take_write, take_end, sh);
    return KW_OK;
}

/* stop: a fatal error, which the recovery answers with a reset. */
static int cmd_stop(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    (void)argc;
    (void)argv;
    kw_fatal_hook(7, NULL);
    return KW_OK;
}

static kw_shell_cmd_t commands[] = {
    { "quit", "", cmd_quit, NULL }, { "starts", "", cmd_starts, NULL }, { "take", "", cmd_take, NULL },
    { "stop", "", cmd_stop, NULL },
};

int main(void);
int main(void)
{
    kw_shell_io_t io;
    uint32_t i;

    starts = (starts >> 16) == 0x57A5u ? starts + 1u : 0x57A50001u;
    kw_kernel_init();
    (void)kw_diag_init();
    KW_LOG_INF("start %u", starts & 0xFFFFu);
    if (kw_dev_init(0) != 0 || kw_shell_serial_io(&io, KW_DT_CONSOLE) != KW_OK)
        test_exit(0xE1);
    kw_shell_init(&shell, &io);
    for (i = 0; i < sizeof(commands) / sizeof(commands[0]); i++)
        if (kw_shell_register(&commands[i]) != KW_OK)
            test_exit(0xE2);
    if (kw_shell_start(&shell, shell_stack, sizeof(shell_stack), 3) != KW_OK)
        test_exit(0xE3);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
