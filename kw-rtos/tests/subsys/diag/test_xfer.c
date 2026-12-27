/* The checked transfer: kw_xfer_get() and the command xfer against a model of the other side on a line that loses, damages, doubles,
 * delays and adds bytes. Time is counted here and nothing waits, so that thousands of transfers take a moment.
 * With KW_XFER_CONSOLE=1 in the environment the program is a shell on its standard input and output instead, for
 * tests/tools/test_xfer_host.py.
 * 바이트가 유실, 손상, 중복, 지연, 추가되는 통신선에서 상대편 모델로 kw_xfer_get()과 xfer 명령의 전송 검증을 시험한다. 시간을
 * 직접 계산하고 실제로 기다리지 않아 수천 번 전송해도 금방 끝난다. 환경 변수 KW_XFER_CONSOLE=1이면
 * tests/tools/test_xfer_host.py용으로 표준 입출력을 쓰는 셸로 실행한다. */
#include <poll.h>
#include <stdlib.h>
#include <unistd.h>
#include <kw/crc.h>
#include <kw/diag.h>
#include <kw/kw_shell.h>
#include <kw/xfer.h>
#include "kw_test.h"

#define FILE_MAX 5000u
static uint8_t file[FILE_MAX];              /* what the other side sends / 상대편이 보내는 내용 */
static uint32_t file_size;

static uint32_t rng;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

/* ---- the line towards the device: bytes with the time at which they arrive --------------------------
 * 장치로 향하는 통신선의 바이트와 각 바이트가 도착하는 시각 */
static struct { uint32_t at; uint8_t c; } line[1u << 16];
static uint32_t head, tail, now, reads;

static void arrive(uint32_t at, uint8_t c)
{
    if (tail < sizeof(line) / sizeof(line[0])) {
        line[tail].at = at;
        line[tail++].c = c;
    }
}

/* ---- faults: one at a place, or by chance -----------------------------------------------------------
 * 특정 위치에 하나씩 또는 무작위로 주입하는 오류 */
enum { NONE, LOSE, FLIP, DOUBLE, LOSE_UNIT, DOUBLE_UNIT, LATE, GARBAGE, FAULTS };
enum { TO_DEVICE, TO_HOST };
static struct { int what; int way; uint32_t at; } one;          /* LOSE..DOUBLE: byte `at`, the others: unit `at`
                                                                 * LOSE..DOUBLE에서는 `at`번째 바이트, 나머지는 `at`번째 단위 */
static uint32_t chance[2][FAULTS];                              /* of 10000 / 10000분율 */
static uint32_t bytes[2], units[2], hits;
static uint32_t lose_every;                                     /* towards the device; 0: none / 장치 방향이며 0이면 없다 */
static int silent, shift;                                       /* a host that says nothing, or sends the wrong block
                                                                 * 아무것도 보내지 않거나 잘못된 블록을 보내는 호스트 */

static int hit(int way, int what, uint32_t n)
{
    int yes = (one.what == what && one.way == way && one.at == n) || (chance[way][what] != 0u && rnd() % 10000u < chance[way][what]);

    hits += (uint32_t)yes;
    return yes;
}

/* Spoils the bytes of a unit; returns their number, at most 2 * n.
 * 한 단위의 바이트를 손상시킨 뒤 개수를 반환한다. 최대 2 * n개다. */
static uint32_t spoil(int way, const uint8_t *in, uint32_t n, uint8_t *to)
{
    uint32_t i, k = 0;

    for (i = 0; i < n; i++) {
        uint32_t at = bytes[way]++;

        if (hit(way, LOSE, at) || (way == TO_DEVICE && lose_every != 0u && at % lose_every == lose_every - 1u))
            continue;
        to[k++] = hit(way, FLIP, at) ? (uint8_t)(in[i] ^ 1u << (at % 8u)) : in[i];
        if (hit(way, DOUBLE, at)) {
            to[k] = to[k - 1u];
            k++;
        }
    }
    return k;
}

/* ---- the host ---------------------------------------------------------------------------------------
 * 호스트 */
static uint32_t requests, served, last_len, ended, end_off, end_result, foreign;
static char text[256];
static uint32_t text_len;

static void send_frame(uint32_t off, uint32_t len)
{
    static uint8_t f[1100], sent[2300];
    uint32_t n, i, u = units[TO_DEVICE]++, crc, start = now + 1u;

    f[0] = 2;
    f[1] = (uint8_t)len; f[2] = (uint8_t)(len >> 8);
    for (i = 0; i < 4u; i++)
        f[3u + i] = (uint8_t)((off + (uint32_t)shift) >> 8 * i);
    memcpy(f + 7, file + off, len);
    crc = kw_crc32(0, f + 1, 6u + len);
    for (i = 0; i < 4u; i++)
        f[7u + len + i] = (uint8_t)(crc >> 8 * i);
    n = spoil(TO_DEVICE, f, len + 11u, sent);
    if (hit(TO_DEVICE, LOSE_UNIT, u))
        return;
    if (hit(TO_DEVICE, LATE, u))
        start += 520u;                                          /* into the time of the next attempt
                                                                 * 다음 시도 시간까지 지연한다 */
    if (hit(TO_DEVICE, GARBAGE, u)) {
        arrive(start, 2);
        for (i = 0; i < u % 9u; i++)
            arrive(start, (uint8_t)rnd());
    }
    for (i = 0; i < n; i++)
        arrive(start + i / 10u, sent[i]);
    if (hit(TO_DEVICE, DOUBLE_UNIT, u))
        for (i = 0; i < n; i++)
            arrive(start + (n + i) / 10u, sent[i]);
}

/* A line of the device: `$KX,off,len[,result]*check`, in small hex. Anything else is not for the host.
 * 장치가 보내는 줄은 소문자 16진수로 된 `$KX,off,len[,result]*check` 형식이다. 그 외에는 호스트용이 아니다. */
static void host_line(const char *s, uint32_t n)
{
    uint32_t v[3] = { 0, 0, 0 }, count = 0, i;
    char sum[6];

    if (n != 0u && s[n - 1u] == '\r')
        n--;
    if (n < 9u || memcmp(s, "$KX,", 4) != 0 || s[n - 5u] != '*')
        return;
    (void)snprintf(sum, sizeof(sum), "*%04x", kw_crc32(0, s + 1, n - 6u) & 0xFFFFu);
    if (memcmp(sum, s + n - 5u, 5) != 0)
        return;
    for (i = 3; i < n - 5u; i++) {
        if (s[i] == ',') {
            if (++count > 3u)
                return;
        } else {
            v[count - 1u] = v[count - 1u] << 4 | (uint32_t)(s[i] <= '9' ? s[i] - '0' : s[i] - 'a' + 10);
        }
    }
    if (count == 3u) {
        ended++;
        end_off = v[0];
        end_result = v[2];
    } else if (count == 2u && v[1] != 0u && v[0] + v[1] <= file_size) {
        served++;
        last_len = v[1];
        if (!silent)
            send_frame(v[0], v[1]);
    } else {
        foreign++;
    }
}

static void host_hears(const char *s, uint32_t n)
{
    uint8_t got[2u * sizeof(text)];
    uint32_t u = units[TO_HOST]++, k = spoil(TO_HOST, (const uint8_t *)s, n, got), times;

    times = hit(TO_HOST, LOSE_UNIT, u) ? 0u : hit(TO_HOST, DOUBLE_UNIT, u) ? 2u : 1u;
    while (times-- != 0u) {
        uint32_t i, from = 0;

        for (i = 0; i < k; i++)
            if (got[i] == '\n') {
                host_line((const char *)got + from, i - from);
                from = i + 1u;
            }
    }
}

/* ---- the stream of the shell ------------------------------------------------------------------------
 * 셸 스트림 */
static uint32_t whole_lines;

static int take_byte(void *ctx, uint32_t timeout)
{
    uint32_t end = now + timeout;

    (void)ctx;
    reads++;
    if (head < tail && (int32_t)(line[head].at - end) <= 0) {
        if ((int32_t)(line[head].at - now) > 0)
            now = line[head].at;
        return line[head++].c;
    }
    now = end;
    return KW_ETIMEOUT;
}

static void put(void *ctx, char c)
{
    (void)ctx;
    if (text_len < sizeof(text))
        text[text_len++] = c;
    if (c != '\n')
        return;
    if (text_len >= 3u && memcmp(text, "$KX", 3) == 0)
        requests++;
    host_hears(text, text_len);
    text_len = 0;
}

static void put_crlf(void *ctx, char c)
{
    if (c == '\n')
        put(ctx, '\r');
    put(ctx, c);
}

static void put_all(void *ctx, const char *s, uint32_t n)
{
    whole_lines++;
    while (n-- != 0u)
        put(ctx, *s++);
}

/* ---- commands that receive --------------------------------------------------------------------------
 * 수신하는 명령 */
static kw_shell_t shell;
static uint32_t got_len, wrong, ends, second_part, fail_write_at;
static int complete_last, end_gives;

static int take_write(void *ctx, const void *data, uint32_t len)
{
    const uint8_t *p = data;

    (void)ctx;
    while (len-- != 0u) {
        if (got_len >= file_size || *p != file[got_len])
            wrong++;
        p++;
        got_len++;
    }
    return fail_write_at != 0u && got_len == fail_write_at ? KW_EIO : KW_OK;
}

static int take_end(void *ctx, int complete)
{
    uint32_t left = second_part;

    ends++;
    complete_last = complete;
    second_part = 0;
    if (complete && left != 0u)
        kw_shell_receive(ctx, left, take_write, take_end, ctx);
    return end_gives;
}

/* take N [M]: N bytes, then M more once these are there.
 * take N [M]은 N바이트를 모두 받은 뒤 M바이트를 더 받는다. */
static int cmd_take(kw_shell_t *sh, int argc, char **argv)
{
    second_part = argc > 2 ? (uint32_t)atoi(argv[2]) : 0u;
    if (argc < 2 || atoi(argv[1]) <= 0)
        return KW_EINVAL;
    kw_shell_receive(sh, (uint32_t)atoi(argv[1]), take_write, take_end, sh);
    return KW_OK;
}

static int words;
static int cmd_words(kw_shell_t *sh, int argc, char **argv)
{
    (void)sh;
    words = argc == 4 && strcmp(argv[1], "a") == 0 && strcmp(argv[2], "bc") == 0 && strcmp(argv[3], "d") == 0;
    return KW_ENOENT;
}

static kw_shell_cmd_t take = { "take", "", cmd_take, NULL }, say = { "words", "", cmd_words, NULL };

/* ---- one transfer -----------------------------------------------------------------------------------
 * 전송 한 번 */
static kw_shell_io_t stream = { .getc = take_byte, .putc = put, .write = put_all };

static void calm(void)
{
    memset(chance, 0, sizeof(chance));
    one.what = NONE;
    lose_every = fail_write_at = 0;
    silent = shift = 0;
    end_gives = KW_OK;
}

static int transfer(uint32_t size, uint32_t second)
{
    char command[48];

    head = tail = now = reads = requests = served = last_len = ended = end_off = end_result = foreign = text_len = 0;
    got_len = wrong = ends = whole_lines = hits = 0;
    memset(bytes, 0, sizeof(bytes));
    memset(units, 0, sizeof(units));
    complete_last = -1;
    file_size = size + second;
    kw_shell_init(&shell, &stream);
    if (second != 0u)
        (void)snprintf(command, sizeof(command), "xfer take %u %u", size, second);
    else
        (void)snprintf(command, sizeof(command), "xfer take %u", size);
    return kw_shell_exec(&shell, command);
}

static int complete(void)
{
    return got_len == file_size && ends == 1u && complete_last == 1 && kw_shell_receive_pending(&shell) == 0u;
}

/* Whatever happened: no wrong byte, one end, nothing left that the shell would take for a command line.
 * 무슨 일이 있어도 잘못된 바이트가 없고 종료는 한 번이며 셸이 명령줄로 인식할 내용이 남지 않는다. */
static int sound(void)
{
    return wrong == 0u && ends == 1u && kw_shell_receive_pending(&shell) == 0u && (head == tail || (int32_t)(line[head].at - now) > 0) &&
           complete_last == (got_len == file_size);
}

/* ---- tests ------------------------------------------------------------------------------------------
 * 테스트 */
static void test_clean(void)
{
    static const uint32_t size[] = { 1, 127, 128, 129, 5000 };
    uint32_t i;

    for (i = 0; i < sizeof(size) / sizeof(size[0]); i++) {
        CHECK(transfer(size[i], 0) == KW_OK);
        CHECK(complete() && wrong == 0 && foreign == 0);
        CHECK(requests == (size[i] + 127u) / 128u + 1u && whole_lines == requests);
        CHECK(ended == 1 && end_off == size[i] && end_result == 0);
    }
    /* A command that receives in two parts: the offsets go on, no block reaches over the end of the first.
     * 두 부분으로 나눠 받는 명령이다. 오프셋은 이어지며 첫 부분의 끝을 넘어가는 블록은 없다. */
    CHECK(transfer(100, 500) == KW_OK && wrong == 0 && got_len == 600 && ends == 2 && complete_last == 1);
    CHECK(requests == 1u + 4u + 1u && ended == 1 && end_off == 600 && end_result == 0);
}

static void test_each_fault(void)
{
    uint32_t at, places[2][2], runs = 0;            /* places: [direction][units], as a transfer without faults has them
                                                     * places는 오류 없는 전송의 [방향][단위]다 */
    int way, what;

    CHECK(transfer(600, 0) == KW_OK && bytes[TO_DEVICE] == 600u + 5u * 11u && units[TO_DEVICE] == 5);
    memcpy(places[0], (uint32_t[]){ bytes[0], units[0] }, sizeof(places[0]));
    memcpy(places[1], (uint32_t[]){ bytes[1], units[1] }, sizeof(places[1]));
    for (way = TO_DEVICE; way <= TO_HOST; way++)
        for (what = LOSE; what < FAULTS; what++) {
            if (way == TO_HOST && (what == LATE || what == GARBAGE))
                continue;
            for (at = 0; at < places[way][what >= LOSE_UNIT]; at++) {
                uint32_t bad;

                calm();
                one.what = what;
                one.way = way;
                one.at = at;
                (void)transfer(600, 0);
                bad = hits != 1u || !complete() || !sound();
                /* The end of a transfer has no repetition: without it the host says that it does not know.
                 * 전송 종료는 반복하지 않는다. 종료를 받지 못하면 호스트는 결과를 알 수 없다고 보고한다. */
                bad |= ended == 0u ? way != TO_HOST : (end_off != 600u || end_result != 0u);
                if (bad != 0u)
                    printf("  fault %d, way %d, at %u\n", what, way, at);
                CHECK(bad == 0u);
                runs++;
            }
        }
    calm();
    CHECK(runs > 3u * 655u);
}

static void test_mixtures(void)
{
    uint32_t seed, done = 0, most = 0;

    for (seed = 1; seed <= 1000u; seed++) {
        int way;

        calm();
        rng = seed * 2654435761u;
        for (way = TO_DEVICE; way <= TO_HOST; way++) {
            chance[way][LOSE] = chance[way][FLIP] = seed % 5u * 5u;
            chance[way][DOUBLE] = seed % 3u * 5u;
            chance[way][LOSE_UNIT] = seed % 7u * 300u;
            chance[way][DOUBLE_UNIT] = seed % 4u * 500u;
        }
        chance[TO_DEVICE][LATE] = seed % 6u * 300u;
        chance[TO_DEVICE][GARBAGE] = seed % 2u * 3000u;
        (void)transfer(600, 0);
        CHECK(sound());
        CHECK(!complete() || (ended <= 2u && (ended == 0u || end_result == 0u)));
        done += (uint32_t)complete();
        most = requests > most ? requests : most;
    }
    calm();
    CHECK(done >= 995u);                                        /* not one that only gives up safely
                                                                 * 안전하게 포기하기만 하는 경우는 제외한다 */
    CHECK(most > 20u);
}

static void test_no_answer(void)
{
    /* Nobody there: 8 attempts for each of the sizes 128, 64, 32 and 16.
     * 상대가 없으면 128, 64, 32, 16 크기마다 8번씩 시도한다. */
    silent = 1;
    CHECK(transfer(600, 0) == KW_ETIMEOUT);
    CHECK(got_len == 0 && ends == 1 && complete_last == 0 && sound());
    CHECK(requests == 32u + 1u && last_len == 16 && ended == 1 && end_off == 0 && end_result == (uint32_t)KW_ETIMEOUT);
    CHECK(now <= 32u * (KW_MS(500) + KW_MS(50)));
    /* The wrong block, always, with a CRC that fits.
     * 항상 CRC가 맞는 잘못된 블록을 보낸다. */
    calm();
    shift = 16;
    CHECK(transfer(600, 0) == KW_ETIMEOUT && got_len == 0 && complete_last == 0 && requests == 33 && end_result == (uint32_t)KW_ETIMEOUT);
    /* Every 40th byte is lost: only the smallest blocks get through, and they do.
     * 40번째 바이트마다 유실된다. 가장 작은 블록만 통과할 수 있고 실제로 통과한다. */
    calm();
    lose_every = 40;
    CHECK(transfer(600, 0) == KW_OK && complete() && sound() && last_len <= 16 && end_result == 0 && end_off == 600);
    /* Nothing but noise: the skipping has an end, too.
     * 잡음뿐이어도 건너뛰기는 끝난다. */
    calm();
    chance[TO_DEVICE][FLIP] = 10000;
    CHECK(transfer(600, 0) == KW_ETIMEOUT && got_len == 0 && complete_last == 0 && sound());
    calm();
}

static void test_results(void)
{
    static const kw_shell_io_t no_input = { .putc = put, .write = put_all };
    static uint8_t block[1025];
    char command[32];

    end_gives = KW_EVERSION;                                    /* the end of the command fails / 명령 종료가 실패한다 */
    CHECK(transfer(300, 0) == KW_EVERSION && complete() && end_off == 300 && end_result == (uint32_t)KW_EVERSION);
    calm();
    fail_write_at = 200;                                        /* one byte in the second block / 두 번째 블록의 한 바이트 */
    CHECK(transfer(600, 0) == KW_EIO && complete() && end_off == 600 && end_result == (uint32_t)KW_EIO);
    calm();
    kw_shell_init(&shell, &stream);                             /* a command that takes nothing, and the words of its line
                                                                 * 아무것도 받지 않는 명령과 해당 명령줄의 단어들 */
    text_len = ended = reads = 0;
    CHECK(kw_shell_exec(&shell, strcpy(command, "xfer  words a  bc d")) == KW_ENOENT && words == 1);
    CHECK(ended == 1 && end_off == 0 && end_result == (uint32_t)KW_ENOENT && reads == 0);
    CHECK(kw_shell_exec(&shell, strcpy(command, "xfer nothing")) == KW_EINVAL && ended == 2 && end_result == (uint32_t)KW_EINVAL);
    CHECK(kw_shell_exec(&shell, strcpy(command, "xfer")) == KW_EINVAL && ended == 2);
    CHECK(kw_shell_exec(&shell, strcpy(command, "xfer xfer xfer words")) == KW_EINVAL && ended == 2 && words == 1);     /* not in itself
         * 자기 자신 안에서는 제외한다 */

    requests = 0;
    CHECK(kw_xfer_get(&stream, 0, block, 0) == KW_EINVAL && kw_xfer_get(&stream, 0, block, 1025) == KW_EINVAL && requests == 0);
    CHECK(kw_xfer_get(&no_input, 0, block, 16) == KW_EINVAL && requests == 0);
    file_size = 1024;
    CHECK(kw_xfer_get(&stream, 0, block, 1024) == KW_OK && memcmp(block, file, 1024) == 0);

    stream.write = NULL;                                        /* a stream without the member, whose lines end with CR LF
                                                                 * 해당 멤버가 없고 줄이 CR LF로 끝나는 스트림 */
    stream.putc = put_crlf;
    CHECK(transfer(600, 0) == KW_OK && complete() && wrong == 0 && whole_lines == 0 && ended == 1 && end_off == 600);
    stream.write = put_all;
    stream.putc = put;
}

/* A line that never goes quiet does not hold the shell: the attempts and what is dropped after each one are limited.
 * 통신선에 입력이 끊이지 않아도 셸은 멈추지 않는다. 시도 횟수와 매번 버리는 양에 제한이 있다. */
#define ENDLESS (8u * 5000u)
static uint32_t babble;
static int babbles(void *ctx, uint32_t timeout)
{
    (void)ctx;
    (void)timeout;
    return ++babble <= ENDLESS ? 'x' : KW_ETIMEOUT;             /* the limit is for a loop without one: the test ends
                                                                 * 무한 루프에 대비한 제한으로 테스트가 끝나게 한다 */
}

static void test_endless_line(void)
{
    kw_shell_io_t io = stream;
    uint8_t block[64];

    calm();
    io.getc = babbles;
    babble = requests = 0;
    CHECK(kw_xfer_get(&io, 0, block, sizeof(block)) == KW_ETIMEOUT && babble > 8u && babble < ENDLESS);
}

/* The end of a transfer that is given up from outside; what comes later is no data.
 * 외부에서 포기한 전송의 끝이다. 그 뒤에 오는 것은 데이터가 아니다. */
static void test_abort(void)
{
    char command[16];

    (void)transfer(10, 0);
    ends = got_len = 0;
    kw_shell_receive_abort(&shell);
    CHECK(ends == 0);                                           /* none is running / 실행 중인 것이 없다 */
    CHECK(kw_shell_exec(&shell, strcpy(command, "take 10")) == KW_OK && kw_shell_receive_pending(&shell) == 10);
    kw_shell_feed(&shell, (char)file[0]);
    kw_shell_receive_abort(&shell);
    CHECK(ends == 1 && complete_last == 0 && got_len == 1 && kw_shell_receive_pending(&shell) == 0);
    CHECK(kw_shell_receive_result(&shell) == KW_ETIMEOUT);
    kw_shell_feed(&shell, 'x');
    CHECK(got_len == 1 && ends == 1);
}

/* ---- the shell on standard input and output ---------------------------------------------------------
 * 표준 입출력을 사용하는 셸 */
static uint32_t crc_seen, left_open;

static int real_getc(void *ctx, uint32_t timeout)
{
    struct pollfd p = { .fd = 0, .events = POLLIN };
    unsigned char c;
    int r;

    (void)ctx;
    do {
        r = poll(&p, 1, timeout == KW_FOREVER ? -1 : (int)(timeout * 1000u / KW_CFG_TICK_HZ));
    } while (r < 0);                                            /* a signal of the simulated core / 모의 코어의 신호 */
    if (r == 0)
        return KW_ETIMEOUT;
    if (read(0, &c, 1) != 1) {
        left_open = 0;
        return KW_EIO;
    }
    return c;
}

static void real_write(void *ctx, const char *s, uint32_t n)
{
    (void)ctx;
    (void)fwrite(s, 1, n, stdout);
    (void)fflush(stdout);
}
static void real_putc(void *ctx, char c) { real_write(ctx, &c, 1); }

static int sum_write(void *ctx, const void *data, uint32_t len)
{
    (void)ctx;
    crc_seen = kw_crc32(crc_seen, data, len);
    got_len += len;
    return KW_OK;
}

static int sum_end(void *ctx, int all)
{
    kw_shell_printf(ctx, "%u bytes, crc %08x\n", got_len, crc_seen);
    return all ? end_gives : KW_ETIMEOUT;
}

/* sum N [result]: receives N bytes, says their CRC and ends with this result.
 * sum N [result]는 N바이트를 받아 CRC를 출력하고 지정한 결과로 끝낸다. */
static int cmd_sum(kw_shell_t *sh, int argc, char **argv)
{
    got_len = crc_seen = 0;
    end_gives = argc > 2 ? atoi(argv[2]) : KW_OK;
    if (argc < 2 || atoi(argv[1]) <= 0)
        return KW_EINVAL;
    kw_shell_receive(sh, (uint32_t)atoi(argv[1]), sum_write, sum_end, sh);
    return KW_OK;
}
static kw_shell_cmd_t sum = { "sum", "", cmd_sum, NULL };

static void console(void)
{
    static const kw_shell_io_t io = { .getc = real_getc, .putc = real_putc, .write = real_write };

    CHECK(kw_shell_register(&sum) == KW_OK);
    kw_shell_init(&shell, &io);
    left_open = 1;
    while (left_open) {
        int c = real_getc(NULL, KW_FOREVER);

        if (c >= 0)
            kw_shell_feed(&shell, (char)c);
    }
}

/* Registers the commands for the tests behind it.
 * 이후 테스트용 명령을 등록한다. */
static void test_start(void)
{
    uint32_t i;

    CHECK(kw_diag_init() == 0);
    CHECK(kw_shell_register(&take) == KW_OK && kw_shell_register(&say) == KW_OK);
    rng = 1;
    for (i = 0; i < FILE_MAX; i++)
        file[i] = (uint8_t)(rnd() % 5u == 0u ? 2u : rnd());     /* many of the byte that starts a frame
                                                                 * 프레임 시작 바이트를 여러 개 넣는다 */
    if (getenv("KW_XFER_CONSOLE") != NULL) {
        console();
        exit(0);
    }
}

KW_TESTS_BEGIN
    KW_TEST(test_start)
    KW_TEST(test_clean)
    KW_TEST(test_each_fault)
    KW_TEST(test_mixtures)
    KW_TEST(test_no_answer)
    KW_TEST(test_results)
    KW_TEST(test_endless_line)
    KW_TEST(test_abort)
KW_TESTS_END
