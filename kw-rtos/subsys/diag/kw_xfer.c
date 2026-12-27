/* The checked transfer (kw/xfer.h) and the shell command xfer. The side that receives asks for each block, so no byte arrives
 * while it is busy, and one of the two sides alone knows the position. A block:
 *
 *     02  length, 2 bytes  offset, 4 bytes  data  CRC-32 of length, offset and data, 4 bytes      (little-endian)
 *
 * The other side is scripts/kwcli/xfer.py.
 * 검증을 거치는 전송(kw/xfer.h)과 셸 명령 xfer다. 수신 측이 블록마다 요청하므로 바쁜 동안에는 아무 바이트도 도착하지 않고
 * 한쪽만 위치를 관리한다. 블록은 02, 길이 2바이트, 오프셋 4바이트, 데이터, 길이와 오프셋과 데이터의 CRC-32 4바이트 순이며 리틀
 * 엔디언이다. 상대편 코드는 scripts/kwcli/xfer.py다. */
#include <string.h>
#include <kw/crc.h>
#include <kw/kw.h>
#include <kw/kw_shell.h>
#include <kw/mline.h>
#include <kw/xfer.h>
#include "diag.h"

#define XFER_NAME  "xfer"
#define XFER_WAIT  KW_MS(500)       /* for the first byte of a frame / 프레임 첫 바이트의 대기 시간 */
#define XFER_GAP   KW_MS(100)       /* between two bytes / 두 바이트 사이의 대기 시간 */
#define XFER_QUIET KW_MS(50)        /* silence after which nothing is on its way any more
                                     * 이 시간 동안 조용하면 전송 중인 데이터가 더 없다고 본다 */
#define XFER_TRIES 8u
#define XFER_LEAST 16u              /* bytes of the smallest block after errors / 오류 후 최소 블록의 바이트 수 */
#define XFER_MOST  1024u
#define XFER_JUNK  4096u            /* a line that talks for ever does not hold the shell
                                     * 계속 데이터가 들어오는 회선이 셸을 붙잡지 않게 한다 */

/* Out of line: the text must not lie on the stack while a block is received and handed on.
 * 블록을 받아 넘기는 동안 텍스트가 스택에 남으면 안 되므로 별도 함수로 둔다. */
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
        io->write(io->ctx, m.buf, n);       /* in one piece: other threads print, too / 다른 스레드도 출력하므로 한 번에 쓴다 */
    else
        for (i = 0; i < n; i++)
            io->putc(io->ctx, m.buf[i]);
}

/* Drops input until the line is quiet.
 * 회선이 조용해질 때까지 입력을 버린다. */
static void drain(const kw_shell_io_t *io)
{
    uint32_t i;

    for (i = 0; i < XFER_JUNK && io->getc(io->ctx, XFER_QUIET) >= 0; i++) { }
}

static uint32_t word_at(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* One frame, which must be the block that was asked for.
 * 프레임 하나를 받는다. 요청한 블록이어야 한다. */
static int get_frame(const kw_shell_io_t *io, uint32_t off, uint8_t *buf, uint32_t len)
{
    uint8_t h[10];                          /* length, offset, CRC / 길이, 오프셋, CRC */
    uint32_t i;
    int c;

    for (i = 0;; i++) {                     /* skip what is no start: the end of a command line, the rest of a frame
                                             * 명령줄 끝이나 프레임의 나머지처럼 시작 표시가 아닌 것은 건너뛴다 */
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
            return KW_EINVAL;               /* late, or doubled: the CRC would fit
                                             * 늦게 왔거나 중복된 경우에도 CRC는 맞을 수 있다 */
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

/* xfer <command>: runs it, hands it the bytes that it waits for, and ends with $KX,<bytes>,0,<result>.
 * xfer <command>는 명령을 실행해 기다리는 바이트를 넘기고 $KX,<bytes>,0,<result>로 끝난다. */
static int cmd_xfer(kw_shell_t *sh, int argc, char **argv)
{
    uint8_t buf[KW_CFG_XFER_BLOCK];
    uint32_t off = 0, block = sizeof(buf), left, n, i;
    char *p;
    int r;

    if (argc < 2 || strcmp(argv[1], XFER_NAME) == 0) {      /* inside itself it gains nothing, and each level costs stack
                                                             * 재귀 호출에 이점이 없고 단계마다 스택을 쓴다 */
        kw_shell_puts(sh, "usage: xfer <command>\n");
        return KW_EINVAL;
    }
    /* The words lie behind each other in the line of the shell, which stays as it is until this handler returns: they become
     * one line again without a second buffer.
     * 셸의 입력 행에 단어가 연달아 놓여 있고 이 핸들러가 반환할 때까지 유지되므로 두 번째 버퍼 없이 다시 한 줄로 합친다. */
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
            kw_shell_receive_abort(sh);     /* what comes later is for the shell again, not for the command
                                             * 이후에 들어오는 입력은 다시 셸이 받으며 명령에는 넘기지 않는다 */
        }
    }
    if (off != 0u)
        drain(&sh->io);                     /* the second copy of the last frame must not become a command line
                                             * 마지막 프레임의 두 번째 복사본이 명령줄이 되면 안 된다 */
    put_line(&sh->io, off, 0u, &r);
    return r;
}

static kw_shell_cmd_t command = { XFER_NAME, "xfer <command>: checked data for it (kw send)", cmd_xfer, NULL };

void kw_diag_xfer_init(void)
{
    (void)kw_shell_register(&command);      /* a name that is taken stays with its owner
                                             * 이미 사용 중인 이름은 기존 소유자에게 남는다 */
}
