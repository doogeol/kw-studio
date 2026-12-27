/* Host test of the frames for I2C targets (kw/drivers/i2c_map.h): three devices whose frames no table could describe,
 * written with the public header only.
 *   query    PARA of a length that nobody knows before the repeated START, and an answer with a CRC over the whole frame
 *   stream   DATA of any length, up to frames without an end, through a few bytes of memory, in both directions
 *   shared   three functions on one address: a gate that may refuse the address itself, a function that takes a SUB away
 *            from another one for a while, and a text whose bytes say where it ends
 * Then every frame again, cut at each of its bytes by STOP, by a repeated START of either direction and by a bus error.
 * I2C 타깃 프레임(kw/drivers/i2c_map.h)의 호스트 테스트다. 표로 기술할 수 없는 세 장치를 공개 헤더만 써서 구현했다. query는
 * 반복 START 전까지 길이를 모르는 PARA와 전체 프레임의 CRC를 포함한 응답을 쓴다. stream은 몇 바이트의 메모리로 끝이 없는
 * 프레임까지 임의 길이 DATA를 양방향으로 처리한다. shared는 한 주소에서 세 함수를 쓴다. 주소 자체를 거부할 수 있는 게이트,
 * 다른 함수의 SUB를 잠시 가져오는 함수, 바이트 내용으로 끝을 알리는 텍스트다. 이어서 모든 프레임을 각 바이트 위치에서 STOP,
 * 양방향의 반복 START, 버스 오류로 끊어 다시 시험한다. */
#include <kw/drivers/i2c_map.h>
#include <kw/kw_work.h>
#include "target_bench.h"

/* The ready-made functions are not in this test.
 * 미리 제공되는 함수들은 이 테스트에 없다. */
kw_workq_t kw_sys_workq;
int kw_msgq_send(kw_msgq_t *mq, const void *item, uint32_t timeout) { (void)mq; (void)item; (void)timeout; return KW_EAGAIN; }
int kw_sem_give(kw_sem_t *s) { (void)s; return KW_OK; }
int kw_evt_set(kw_evt_t *e, uint32_t b) { (void)e; (void)b; return KW_OK; }
int kw_work_submit(kw_workq_t *wq, kw_work_t *w) { (void)wq; (void)w; return 1; }

#define OUR   0x48u
#define PUT(s) bench_put(OUR, s, (int)sizeof(s) - 1, 1)
#define PUTS(s) bench_put(OUR, s, (int)sizeof(s) - 1, 0)
#define ENDS  (KW_I2C_AT_SUB | KW_I2C_AT_STOP | KW_I2C_AT_ERR)      /* asked for by every command here
     * 여기의 모든 명령이 요청한다. */

static struct kw_i2c_port P;
static struct kw_i2c_use U[3];
static uint8_t room[340];
static int begun, ended_;                   /* write frames that a command has claimed, and those that it was told the end of
                                             * 명령이 처리하기로 한 쓰기 프레임과 종료를 통보받은 프레임 */
static char log_[8];                        /* how the last ones ended: Z (STOP), E
                                             * 뒤쪽 프레임들의 종료 방식은 Z(STOP) 또는 E다. */
static int nlog;

static void ends(const struct kw_i2c_frame *f, uint32_t ev)
{
    if (f->b[0] & 1u)                                               /* a read alone / 읽기만 하는 경우 */
        return;
    if (ev == KW_I2C_AT_SUB) {
        begun++;
    } else if (ev & (KW_I2C_AT_STOP | KW_I2C_AT_ERR)) {
        ended_++;
        CHECK(nlog < 7);
        log_[nlog++] = ev == KW_I2C_AT_STOP ? 'Z' : 'E';
        log_[nlog] = 0;
    }
}
static int logged(const char *what)
{
    int same = strcmp(log_, what) == 0;

    if (!same)
        printf("ends %s, not %s\n", log_, what);
    nlog = 0;
    log_[0] = 0;
    return same;
}
static uint32_t st(uint32_t why)            /* how often, since the last call / 마지막 호출 이후의 횟수 */
{
    uint32_t n = P.stat[why];

    P.stat[why] = 0;
    return n;
}
static int quiet(void)
{
    uint32_t i, n = 0;

    for (i = 0; i < KW_I2C_FAIL_N; i++)
        n += P.stat[i];
    return n == 0u && begun == ended_ && DATA->bus.irq_lock.locked == 0u && kw_sim_violations == 0u;
}
static void bind(uint32_t cap)
{
    const struct kw_i2c_target as = { .addr = OUR };

    begun = ended_ = nlog = 0;
    log_[0] = 0;
    CHECK(kw_i2c_port_bind(&P, BUS, &as, room, cap) == KW_OK);
}
static void unbind(void) { CHECK(quiet() && kw_i2c_port_unbind(&P) == KW_OK && BUS->state->refs == 0u); }

/* ---- query -----------------------------------------------------------------------------------------------------------
 * 요청과 응답 */
#define ARGS 300u                           /* the most that a question may have / 요청에 들어갈 수 있는 최대 크기 */
static uint8_t answer[6];
static uint32_t armed, answered;
/* W 0x51 PARA[0..300] Sr R: number of PARA bytes (2), their sum (2), CRC-8 over everything since the first START.
 * W 0x51 PARA STOP arms the device with the number of bytes.
 * W 0x51 PARA[0..300] Sr R로 PARA 바이트 수(2), 합(2), 첫 START 이후 전체의 CRC-8을 받는다. W 0x51 PARA STOP은 바이트 수로
 * 장치를 준비시킨다. */
static int query(struct kw_i2c_frame *f, uint32_t ev)
{
    const uint8_t *para = kw_i2c_frame_para(f);
    uint32_t i, sum = 0;

    ends(f, ev);
    if (ev == KW_I2C_AT_SUB && !(f->b[0] & 1u)) {
        kw_i2c_frame_set(f, ARGS, 0);
    } else if (ev == KW_I2C_AT_READ) {
        if (f->rd == 0u)
            return KW_I2C_T_NACK;                                   /* no question, no answer / 요청이 없으면 응답도 없다. */
        CHECK(f->sr == 1u && f->b[f->rd] == (OUR << 1 | 1u) && f->rd == 2u + f->p && f->got == 0u);
        for (i = 0; i < f->p; i++)
            sum += para[i];
        answer[0] = (uint8_t)(f->p >> 8);
        answer[1] = (uint8_t)f->p;
        answer[2] = (uint8_t)(sum >> 8);
        answer[3] = (uint8_t)sum;
        answer[4] = kw_i2c_pec(kw_i2c_pec(0, f->b, f->n), answer, 4);
        kw_i2c_frame_send(f, answer, 5);
        answered++;
    } else if (ev == KW_I2C_AT_STOP && !(f->b[f->rd] & 1u)) {
        armed = f->p;
    }
    return KW_I2C_T_ACK;
}
static const struct kw_i2c_cmd query_cmds[] = {
    { .sub = 0x51, .flags = KW_I2C_C_R | KW_I2C_C_PVAR, .at = ENDS | KW_I2C_AT_READ, .fn = query },
};
static const struct kw_i2c_unit query_unit = { .cmds = query_cmds, .n = 1, .sub_len = 1 };

/* Asks with n bytes of PARA; 1: the answer is right.
 * PARA n바이트로 요청한다. 1이면 응답이 맞다. */
static int ask(uint32_t n)
{
    uint8_t all[2 + ARGS + 1 + 4], r[7];
    uint32_t i, sum = 0;

    all[0] = OUR << 1;
    all[1] = 0x51;
    for (i = 0; i < n; i++)
        sum += all[2 + i] = (uint8_t)rnd();
    all[2 + n] = OUR << 1 | 1u;
    if (bench_put(OUR, all + 1, (int)n + 1, 0) != (int)n + 1 || bench_get(OUR, r, 7) != 7)
        return 0;
    memcpy(all + 3 + n, r, 4);
    return r[0] == n >> 8 && r[1] == (n & 0xFFu) && r[2] == (sum >> 8 & 0xFFu) && r[3] == (sum & 0xFFu) &&
           r[4] == kw_i2c_pec(0, all, 7 + n) && r[5] == 0xFF && r[6] == 0xFF;
}

static void test_query(void)
{
    static const uint8_t big[ARGS + 2] = { 0x51 };
    uint32_t n;
    uint8_t r[2];

    bind(sizeof room);
    CHECK(kw_i2c_port_attach(&P, &U[0], &query_unit, NULL, 0) == KW_OK);
    for (n = 0; n <= ARGS; n += n < 9u ? 1u : 97u)
        CHECK(ask(n) && logged("Z"));
    CHECK(ask(ARGS) && logged("Z"));
    armed = 99;
    CHECK(PUT("\x51") == 1 && armed == 0u && PUT("\x51\x01\x02\x03") == 4 && armed == 3u && logged("ZZ"));
    CHECK(bench_get(OUR, r, 1) == 0 && st(KW_I2C_FAIL_REFUSED) == 1u);                 /* STOP came between: no question
         * 중간에 STOP이 와서 요청이 없다. */
    CHECK(bench_put(OUR, big, ARGS + 2, 1) == ARGS + 1 && st(KW_I2C_FAIL_ACCESS) == 1u && logged("E"));
    unbind();
    bind(6);                                                        /* DEV+W, SUB, 3 of PARA, DEV+R
         * DEV+W, SUB, PARA 3바이트, DEV+R 순 */
    CHECK(kw_i2c_port_attach(&P, &U[0], &query_unit, NULL, 0) == KW_OK);
    CHECK(ask(3) && PUT("\x51\x01\x02\x03\x04") == 5 && armed == 4u && logged("ZZ"));
    CHECK(PUT("\x51\x01\x02\x03\x04\x05") == 5 && st(KW_I2C_FAIL_LENGTH) == 1u && logged("E"));
    CHECK(PUTS("\x51\x01\x02\x03\x04") == 5 && bench_get(OUR, r, 1) == 0 && st(KW_I2C_FAIL_LENGTH) == 1u && logged("E"));
    unbind();
}

/* ---- stream ----------------------------------------------------------------------------------------------------------
 * 스트림 */
#define HALF 24u
static uint8_t ring[2u * HALF + 8u];        /* and 8 bytes that nobody may touch / 아무도 건드리면 안 되는 8바이트도 있다. */
static uint32_t taken, stored, left;        /* bytes that were looked at; those of the last whole frame; to send
                                             * 확인한 바이트 수, 마지막 완전한 프레임의 바이트 수, 보낼 바이트 수 */
static uint8_t byte_at(uint32_t i) { return (uint8_t)(i * 7u + (i >> 8) + (i >> 16)); }
static uint32_t count_of(const uint8_t *b) { return (uint32_t)b[0] << 16 | (uint32_t)b[1] << 8 | b[2]; }

/* W 34 01 COUNT(3) DATA[COUNT]     W 35 01 DATA until STOP     W 36 01 COUNT(3) Sr R DATA[COUNT]
 * W 34 01 COUNT(3) DATA[COUNT], W 35 01 DATA(STOP까지), W 36 01 COUNT(3) Sr R DATA[COUNT] 형식 */
static int stream(struct kw_i2c_frame *f, uint32_t ev)
{
    uint32_t i, n;

    ends(f, ev);
    switch (ev) {
    case KW_I2C_AT_PARA:
        if (f->sub == 0x0136u)
            break;
        taken = 0;
        kw_i2c_frame_set(f, f->p, f->sub == 0x0134u ? count_of(kw_i2c_frame_para(f)) : UINT32_MAX);
        kw_i2c_frame_recv(f, ring, HALF);
        break;
    case KW_I2C_AT_DATA:
    case KW_I2C_AT_STOP:
        if (f->sub == 0x0136u)
            break;
        CHECK(f->got - taken <= HALF && f->n == 3u + f->p);
        for (; taken < f->got; taken++)
            CHECK(ring[taken % (2u * HALF)] == byte_at(taken));
        if (ev == KW_I2C_AT_STOP)
            stored = f->got;
        else if (f->got < f->d)
            kw_i2c_frame_recv(f, ring + f->got % (2u * HALF), HALF);
        break;
    case KW_I2C_AT_READ:
        left = f->rd != 0u ? count_of(kw_i2c_frame_para(f)) : 0u;
        break;
    case KW_I2C_AT_TX:
        n = 1u + rnd() % HALF;
        n = n < left ? n : left;
        for (i = 0; i < n; i++)
            ring[i] = byte_at(f->got + i);
        left -= n;
        kw_i2c_frame_send(f, ring, n);
        break;
    default:
        break;
    }
    return KW_I2C_T_ACK;
}
#define STREAM (ENDS | KW_I2C_AT_PARA | KW_I2C_AT_DATA)
static const struct kw_i2c_cmd stream_cmds[] = {
    { .sub = 0x0134, .flags = KW_I2C_C_W, .para = 3, .at = STREAM, .fn = stream },
    { .sub = 0x0135, .flags = KW_I2C_C_W | KW_I2C_C_VAR, .at = STREAM, .fn = stream },
    { .sub = 0x0136, .flags = KW_I2C_C_R, .para = 3, .at = ENDS | KW_I2C_AT_READ | KW_I2C_AT_TX, .fn = stream },
};
static const struct kw_i2c_unit stream_unit = { .cmds = stream_cmds, .n = 3, .sub_len = 2, .flags = KW_I2C_U_SUB_LE };

/* n bytes behind the head of a frame; stops without STOP.
 * 프레임 앞부분 뒤에 n바이트를 보낸다. STOP 없이 멈춘다. */
static uint32_t pour(const void *head, int k, uint32_t n)
{
    uint32_t i;

    CHECK(bench_put(OUR, head, k, 0) == k);
    for (i = 0; i < n && bench_write(byte_at(i)); i++)
        ;
    return i;
}

static void test_stream(void)
{
    static const uint32_t sizes[] = { 0, 1, 23, 24, 25, 48, 49, 255, 256, 65534, 65535, 65536, 65537, 140000 };
    uint32_t i, k;

    memset(ring, 0xEE, sizeof ring);
    bind(7);                                /* frames of 140000 bytes in a port of 7: what is kept, and DEV+R
                                             * 7바이트 포트에서 140000바이트 프레임으로 유지되는 내용과 DEV+R을 확인한다. */
    CHECK(kw_i2c_port_attach(&P, &U[0], &stream_unit, NULL, 0) == KW_OK);
    for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        const uint32_t n = sizes[i];
        uint8_t head[5] = { 0x34, 0x01, (uint8_t)(n >> 16), (uint8_t)(n >> 8), (uint8_t)n };

        stored = 99;
        CHECK(pour(head, 5, n) == n);
        bench_stop_condition();
        CHECK(stored == n && logged("Z"));
        CHECK(pour(head, 5, n + 1u) == n && st(KW_I2C_FAIL_LENGTH) == 1u);              /* one too many / 하나 초과 */
        bench_stop_condition();
        CHECK(logged("E"));
        if (n != 0u) {
            stored = 99;
            CHECK(pour(head, 5, n - 1u) == n - 1u);                                     /* one too few / 하나 부족 */
            bench_stop_condition();
            CHECK(stored == 99u && st(KW_I2C_FAIL_LENGTH) == 1u && logged("E"));
        }
        CHECK(pour("\x35\x01", 2, n) == n);
        bench_stop_condition();
        CHECK(stored == n && logged("Z"));
        head[0] = 0x36;
        CHECK(bench_put(OUR, head, 5, 0) == 5 && bench_start(OUR, 1) == 1);
        for (k = 0; k < n; k++)
            CHECK(bench_read(1) == byte_at(k));
        CHECK(bench_read(1) == 0xFF && bench_read(0) == 0xFF);
        bench_stop_condition();
        CHECK(logged("Z"));
    }
    for (i = 2u * HALF; i < sizeof ring; i++)
        CHECK(ring[i] == 0xEE);
    unbind();
}

/* ---- shared ----------------------------------------------------------------------------------------------------------
 * 공유 */
static int busy, alert, taken_away, locked;
static uint8_t reg[4], sealed[2] = { 0x5E, 0xA1 }, private_[4], one, text[16], message[16];
static uint32_t ntext, nmessage, escape;

/* Without SUB: asked at the address byte, before the others.
 * SUB 없이 주소 바이트에서 다른 쪽보다 먼저 요청받는다. */
static int gate(struct kw_i2c_frame *f, uint32_t ev)
{
    static const uint8_t code[] = { 0xA7, 0x01 };

    if (ev == KW_I2C_AT_SUB)
        kw_i2c_frame_send(f, code, 1);                              /* of no effect if it passes the frame on
             * 프레임을 다음으로 넘기면 효과가 없다. */
    if (ev == KW_I2C_AT_SUB)
        return busy ? KW_I2C_T_NACK : (f->b[0] & 1u) && !f->sr && alert ? KW_I2C_T_ACK : KW_I2C_F_PASS;
    if (ev == KW_I2C_AT_READ)
        kw_i2c_frame_send(f, code, sizeof code);
    else if (ev == KW_I2C_AT_STOP)
        alert = f->got < sizeof code;                               /* seen as a whole / 전체로 확인한다. */
    return KW_I2C_T_ACK;
}
/* Has SUB 0x10 instead of the register there as long as taken_away is set. It makes up its mind late.
 * taken_away가 설정된 동안 기존 레지스터 대신 SUB 0x10을 맡는다. 뒤늦게 결정한다. */
static int thief(struct kw_i2c_frame *f, uint32_t ev)
{
    if (ev == KW_I2C_AT_SUB) {
        kw_i2c_frame_set(f, 0, 4);
        if (f->b[0] & 1u)
            kw_i2c_frame_send(f, private_, 4);
        else
            kw_i2c_frame_recv(f, private_, 4);
        if (!taken_away)
            return KW_I2C_F_PASS;
    }
    ends(f, ev);
    return KW_I2C_T_ACK;
}
static int table(struct kw_i2c_frame *f, uint32_t ev)
{
    ends(f, ev);
    return ev == KW_I2C_AT_SUB && f->sub == 0x2Fu && locked ? KW_I2C_T_NACK : KW_I2C_T_ACK;
}
/* W 0x20, then a text that 0x7E ends; 0x7D: the next byte is meant as it is, and has to be 0x7D or 0x7E.
 * W 0x20 뒤에 0x7E로 끝나는 텍스트가 온다. 0x7D 뒤의 바이트는 그대로 해석하며 0x7D 또는 0x7E여야 한다. */
static int text_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    ends(f, ev);
    if (ev == KW_I2C_AT_PARA) {
        ntext = escape = 0;
        kw_i2c_frame_set(f, 0, UINT32_MAX);
        kw_i2c_frame_recv(f, &one, 1);
    } else if (ev == KW_I2C_AT_BYTE) {
        if (escape && f->byte != 0x7Du && f->byte != 0x7Eu)
            return KW_I2C_T_NACK;
        if (!escape && f->byte == 0x7Eu) {
            kw_i2c_frame_set(f, 0, f->got);
        } else if (!escape && f->byte == 0x7Du) {
            escape = 1;
        } else {
            if (ntext == sizeof text)
                return KW_I2C_T_NACK;
            text[ntext++] = f->byte;
            escape = 0;
        }
    } else if (ev == KW_I2C_AT_DATA && f->got < f->d) {
        kw_i2c_frame_recv(f, &one, 1);
    } else if (ev == KW_I2C_AT_STOP) {
        nmessage = ntext;
        memcpy(message, text, ntext);
    }
    return KW_I2C_T_ACK;
}
static const struct kw_i2c_cmd gate_cmd = { .flags = KW_I2C_C_RW, .at = KW_I2C_AT_SUB | KW_I2C_AT_READ | KW_I2C_AT_STOP, .fn = gate };
static const struct kw_i2c_cmd thief_cmds[] = { { .sub = 0x10, .flags = KW_I2C_C_RW, .data = 4, .at = ENDS, .fn = thief } };
static const struct kw_i2c_cmd table_cmds[] = {
    { .sub = 0x10, .flags = KW_I2C_C_RW, .data = 4, .mem = reg, .at = ENDS, .fn = table },
    { .sub = 0x20, .flags = KW_I2C_C_W, .at = ENDS | KW_I2C_AT_PARA | KW_I2C_AT_BYTE | KW_I2C_AT_DATA, .fn = text_fn },
    { .sub = 0x2F, .flags = KW_I2C_C_RW, .data = 2, .mem = sealed, .at = ENDS, .fn = table },
};
static const struct kw_i2c_unit gate_unit = { .any = &gate_cmd }, thief_unit = { .cmds = thief_cmds, .n = 1, .sub_len = 1 },
                                table_unit = { .cmds = table_cmds, .n = 3, .sub_len = 1 };

static void bind_shared(void)
{
    bind(16);
    CHECK(kw_i2c_port_attach(&P, &U[0], &table_unit, NULL, 0) == KW_OK);
    CHECK(kw_i2c_port_attach(&P, &U[1], &thief_unit, NULL, 0) == KW_EEXIST);
    CHECK(kw_i2c_port_attach(&P, &U[1], &thief_unit, NULL, 1) == KW_OK);
    CHECK(kw_i2c_port_attach(&P, &U[2], &gate_unit, NULL, 0) == KW_OK);
}

static void test_shared(void)
{
    uint8_t r[4];

    memset(private_, 0, sizeof private_);
    busy = alert = taken_away = locked = 0;
    bind_shared();
    CHECK(PUT("\x10\x01\x02\x03\x04") == 5 && memcmp(reg, "\x01\x02\x03\x04", 4) == 0 && private_[0] == 0 && logged("Z"));
    CHECK(PUTS("\x10") == 1 && bench_get(OUR, r, 4) == 4 && memcmp(r, reg, 4) == 0 && logged("Z"));
    taken_away = 1;
    CHECK(PUT("\x10\x11\x12\x13\x14") == 5 && reg[0] == 1 && memcmp(private_, "\x11\x12\x13\x14", 4) == 0 && logged("Z"));
    taken_away = 0;

    /* the address itself is refused, until the device is ready
     * 장치가 준비될 때까지 주소 자체를 거부한다. */
    busy = 1;
    CHECK(bench_start(OUR, 0) == 0 && bench_start(OUR, 1) == 0 && bench_start(OUR, 0) == 0);
    busy = 0;
    CHECK(PUTS("\x10") == 1 && st(KW_I2C_FAIL_REFUSED) == 3u);
    alert = 1;                                                      /* behind a repeated START it is a register, else the alert
         * 반복 START 뒤에는 레지스터이고 아니면 알림이다. */
    CHECK(bench_get(OUR, r, 4) == 4 && r[0] == 1 && alert);
    CHECK(bench_get(OUR, r, 3) == 3 && memcmp(r, "\xA7\x01\xFF", 3) == 0 && !alert);
    CHECK(bench_get(OUR, r, 1) == 1 && r[0] == 1 && logged("Z"));

    /* a SUB that was refused leads to nothing, by no way
     * 거부된 SUB는 어떤 경로로도 이어지지 않는다. */
    locked = 1;
    CHECK(PUT("\x2F") == 0 && bench_get(OUR, r, 2) == 0 && PUTS("\x2F") == 0 && bench_get(OUR, r, 2) == 0);
    CHECK(st(KW_I2C_FAIL_REFUSED) == 2u && st(KW_I2C_FAIL_UNKNOWN) == 2u && logged("EE"));
    locked = 0;
    CHECK(PUTS("\x2F") == 1 && bench_get(OUR, r, 2) == 2 && memcmp(r, sealed, 2) == 0 && logged("Z"));

    CHECK(PUT("\x20\x7E") == 2 && nmessage == 0u && PUT("\x20" "ab\x7D\x7E\x7D\x7D" "c\x7E") == 9);
    CHECK(nmessage == 5u && memcmp(message, "ab\x7E\x7D" "c", 5) == 0 && logged("ZZ"));
    CHECK(PUT("\x20" "a\x7D" "b\x7E") == 3 && st(KW_I2C_FAIL_REFUSED) == 1u && nmessage == 5u);
    CHECK(PUT("\x20" "a\x7E" "b") == 3 && st(KW_I2C_FAIL_LENGTH) == 1u && nmessage == 5u && logged("EE"));
    CHECK(PUT("\x20" "a") == 2 && st(KW_I2C_FAIL_LENGTH) == 1u && nmessage == 5u && logged("E"));
    unbind();
}

/* ---- every frame, cut everywhere -------------------------------------------------------------------------------------
 * 모든 프레임을 모든 위치에서 끊어 본다. */
enum { STOP, WRITE, READ, BROKEN, CUTS };
/* Frame b of n bytes, cut behind each of them; bit k of whole: k bytes are a frame. sub: bytes of SUB.
 * n바이트 프레임 b를 각 바이트 뒤에서 끊는다. whole의 비트 k는 k바이트가 한 프레임이라는 뜻이다. sub는 SUB의 바이트 수다. */
static void cut(const char *b, int n, uint32_t whole, int sub)
{
    int k, how, good, got;
    uint8_t r[5];

    CHECK(bench_put(OUR, b, n, 1) == n && logged("Z"));             /* a read alone goes to this one
         * 읽기만 하면 이쪽으로 간다. */
    for (k = 0; k <= n; k++)
        for (how = 0; how < CUTS; how++) {
            good = (int)(whole >> k & 1u);
            CHECK(bench_put(OUR, b, k, 0) == k);
            if (how == BROKEN) {
                bench_error();
                CHECK(st(KW_I2C_FAIL_ABORT) == 1u && logged(k >= sub ? "E" : ""));
            } else if (how == STOP) {
                bench_stop_condition();
                CHECK(logged(k < sub ? "" : good ? "Z" : "E"));
            } else if (how == WRITE) {                              /* the same frame, whole / 같은 프레임 전체 */
                CHECK(bench_put(OUR, b, n, 1) == n && logged(k < sub ? "Z" : good ? "ZZ" : "EZ"));
            } else {
                answered = 0;
                got = bench_get(OUR, r, 5);
                if (b[0] == 0x51 && k != 0)
                    CHECK(got == 5 && answered == 1u && r[1] == k - 1);
                else if (b[0] == 0x51)
                    CHECK(got == 0 && st(KW_I2C_FAIL_REFUSED) == 1u);
                else if (b[0] == 0x10)
                    CHECK(got == 5 && memcmp(r, "\x01\x02\x03\x04\xFF", 5) == 0);
                else
                    CHECK(got == 0 && st(KW_I2C_FAIL_ACCESS) == 1u);
                CHECK(logged(k < sub ? "" : good ? "Z" : "E"));
            }
            CHECK(st(KW_I2C_FAIL_LENGTH) == (uint32_t)(!good && k != 0 && how != BROKEN) && quiet());
            CHECK(bench_put(OUR, b, n, 1) == n && logged("Z") && quiet());      /* and the next one is untouched
                 * 다음 프레임은 영향을 받지 않는다. */
        }
}

static void test_cuts(void)
{
    bind(sizeof room);
    CHECK(kw_i2c_port_attach(&P, &U[0], &query_unit, NULL, 0) == KW_OK);
    cut("\x51\x01\x02\x03\x04\x05\x06", 7, 0xFE, 1);
    unbind();
    bind(6);
    CHECK(kw_i2c_port_attach(&P, &U[0], &stream_unit, NULL, 0) == KW_OK);
    cut("\x34\x01\x00\x00\x03\x00\x07\x0E", 8, 1u << 8, 2);
    cut("\x35\x01\x00\x07\x0E\x15", 6, 0x7C, 2);
    unbind();
    bind_shared();
    cut("\x20\x7D\x7E" "ab\x7E", 6, 1u << 6, 1);
    cut("\x10\x01\x02\x03\x04", 5, 1u << 5 | 1u << 1, 1);
    unbind();
}

int main(void)
{
    int prefetch;

    for (prefetch = 0; prefetch < 2; prefetch++) {
        bench_reset(prefetch, 0);
        test_query();
        test_stream();
        test_shared();
        test_cuts();
    }
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
