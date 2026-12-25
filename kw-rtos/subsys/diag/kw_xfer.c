/* The checked transfer (kw/xfer.h) and the shell command xfer. The side that receives asks for each block, so no byte arrives
 * while it is busy, and one of the two sides alone knows the position. A block:
 *
 *     02  length, 2 bytes  offset, 4 bytes  data  CRC-32 of length, offset and data, 4 bytes      (little-endian)
 *
 * The other side is scripts/kwcli/xfer.py. */
#include <string.h>
#include <kw/crc.h>
#include <kw/kw.h>
#include <kw/kw_shell.h>
#include <kw/mline.h>
#include <kw/xfer.h>
#include "diag.h"

#define XFER_NAME  "xfer"
#define XFER_WAIT  KW_MS(500)       /* for the first byte of a frame */
#define XFER_GAP   KW_MS(100)       /* between two bytes */
#define XFER_QUIET KW_MS(50)        /* silence after which nothing is on its way any more */
#define XFER_TRIES 8u
#define XFER_LEAST 16u              /* bytes of the smallest block after errors */
#define XFER_MOST  1024u
#define XFER_JUNK  4096u            /* a line that talks for ever does not hold the shell */

/* Out of line: the text must not lie on the stack while a block is received and handed on. */
static __attribute__((noinline)) void put_line(const kw_shell_io_t *io, uint32_t off, uint32_t len, const int *result)
{
    struct kw_mline m;
    uint32_t n, i;

    kw_mline_begin(&m, 'X');
    kw_mline_hex(&m, off);
    kw_mline_hex(&m, len);
    if (result != NULL)
        kw_mline_hex(&m, (uint32_t)*result);
    n = kw_mline_end(&m);
    if (io->write != NULL)
        io->write(io->ctx, m.buf, n);       /* in one piece: other threads print, too */
    else
        for (i = 0; i < n; i++)
            io->putc(io->ctx, m.buf[i]);
}

/* Drops input until the line is quiet. */
static void drain(const kw_shell_io_t *io)
{
    uint32_t i;

    for (i = 0; i < XFER_JUNK && io->getc(io->ctx, XFER_QUIET) >= 0; i++) { }
}

static uint32_t word_at(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* One frame, which must be the block that was asked for. */
static int get_frame(const kw_shell_io_t *io, uint32_t off, uint8_t *buf, uint32_t len)
{
    uint8_t h[10];                          /* length, offset, CRC */
    uint32_t i;
    int c;

    for (i = 0;; i++) {                     /* skip what is no start: the end of a command line, the rest of a frame */
        c = io->getc(io->ctx, XFER_WAIT);
        if (c < 0 || i > len + 16u)
            return KW_ETIMEOUT;
        if (c == 0x02)
            break;
    }
    for (i = 0; i < len + 10u; i++) {
        c = io->getc(io->ctx, XFER_GAP);
        if (c < 0)
            return KW_ETIMEOUT;
        if (i < 6u)
            h[i] = (uint8_t)c;
        else if (i < 6u + len)
            buf[i - 6u] = (uint8_t)c;
        else
            h[i - len] = (uint8_t)c;
        if (i == 5u && ((h[0] | (uint32_t)h[1] << 8) != len || word_at(h + 2) != off))
            return KW_EINVAL;               /* late, or doubled: the CRC would fit */
    }
    return kw_crc32(kw_crc32(0u, h, 6u), buf, len) == word_at(h + 6) ? KW_OK : KW_EIO;
}

int kw_xfer_get(const kw_shell_io_t *io, uint32_t off, uint8_t *buf, uint32_t len)
{
    uint32_t tries;

    if (len == 0u || len > XFER_MOST || io->getc == NULL)
        return KW_EINVAL;
    for (tries = 0; tries < XFER_TRIES; tries++) {
        put_line(io, off, len, NULL);
        if (get_frame(io, off, buf, len) == KW_OK)
            return KW_OK;
        drain(io);
    }
    return KW_ETIMEOUT;
}

/* xfer <command>: runs it, hands it the bytes that it waits for, and ends with $KX,<bytes>,0,<result>. */
static int cmd_xfer(kw_shell_t *sh, int argc, char **argv)
{
    uint8_t buf[KW_CFG_XFER_BLOCK];
    uint32_t off = 0, block = sizeof(buf), left, n, i;
    char *p;
    int r;

    if (argc < 2 || strcmp(argv[1], XFER_NAME) == 0) {      /* inside itself it gains nothing, and each level costs stack */
        kw_shell_puts(sh, "usage: xfer <command>\n");
        return KW_EINVAL;
    }
    /* The words lie behind each other in the line of the shell, which stays as it is until this handler returns: they become
     * one line again without a second buffer. */
    for (p = argv[1]; p < argv[argc - 1]; p++)
        if (*p == '\0')
            *p = ' ';
    r = kw_shell_exec(sh, argv[1]);
    while ((left = kw_shell_receive_pending(sh)) != 0u) {
        n = left < block ? left : block;
        r = kw_xfer_get(&sh->io, off, buf, n);
        if (r == KW_OK) {
            for (i = 0; i < n; i++)
                kw_shell_feed(sh, (char)buf[i]);
            off += n;
            r = kw_shell_receive_result(sh);
        } else if (r == KW_ETIMEOUT && block > XFER_LEAST) {
            block = block / 2u > XFER_LEAST ? block / 2u : XFER_LEAST;
        } else {
            kw_shell_receive_abort(sh);     /* what comes later is for the shell again, not for the command */
        }
    }
    if (off != 0u)
        drain(&sh->io);                     /* the second copy of the last frame must not become a command line */
    put_line(&sh->io, off, 0u, &r);
    return r;
}

static kw_shell_cmd_t command = { XFER_NAME, "xfer <command>: checked data for it (kw send)", cmd_xfer, NULL };

void kw_diag_xfer_init(void)
{
    (void)kw_shell_register(&command);      /* a name that is taken stays with its owner */
}
