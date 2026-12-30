/* Host test of the frames for I2C targets (kw/drivers/i2c_map.h), with the driver xi2c and the model of its controller:
 * what every flag, point, part and call is for, and every way in which a frame fails. test_i2c_frames.c does the same
 * with random commands and a random controller.
 * xi2c 드라이버와 컨트롤러 모델로 I2C 타깃 프레임(kw/drivers/i2c_map.h)을 호스트 테스트한다. 각 플래그, 처리 시점, 구성 부분,
 * 호출의 용도와 프레임이 실패하는 모든 경우를 다룬다. test_i2c_frames.c는 같은 내용을 무작위 명령과 컨트롤러로 시험한다. */
#include <stdlib.h>
#include <kw/drivers/i2c_map.h>
#include <kw/kw_work.h>
#include "target_bench.h"

#define OUR 0x48u
#define ALL 0x01FFu                         /* every KW_I2C_AT_* / 모든 KW_I2C_AT_* 값 */

/* ---- the kernel calls of the ready-made functions, as a record -------------------------------------------------------
 * 기본 제공 함수의 커널 호출 기록 */
static union { struct kw_i2c_rec rec; uint8_t room[64]; } q;       /* the one message of the queue / 큐에 있는 메시지 하나 */
static int q_n, sems, works_, events_;
static uint32_t bits;
kw_workq_t kw_sys_workq;

int kw_msgq_send(kw_msgq_t *mq, const void *item, uint32_t timeout)
{
    CHECK(timeout == KW_NO_WAIT);
    if (q_n)
        return KW_EAGAIN;
    memcpy(&q, item, mq->item);
    q_n = 1;
    return KW_OK;
}
int kw_sem_give(kw_sem_t *s) { (void)s; sems++; return KW_OK; }
int kw_evt_set(kw_evt_t *e, uint32_t b) { (void)e; bits |= b; events_++; return KW_OK; }
int kw_work_submit(kw_workq_t *wq, kw_work_t *w) { CHECK(wq == &kw_sys_workq && w != NULL); works_++; return 1; }
static const uint8_t *q_data(void) { return (const uint8_t *)&q + offsetof(struct kw_i2c_rec, data); }

/* ---- a port and its frames -------------------------------------------------------------------------------------------
 * 포트와 프레임 */
static struct kw_i2c_port P;
static struct kw_i2c_use U, U2, U3;
static uint8_t room[40];

static uint32_t st(uint32_t why)            /* how often, since the last call / 마지막 호출 이후의 횟수 */
{
    uint32_t n = P.stat[why];

    P.stat[why] = 0;
    return n;
}
static int quiet(void)                      /* nothing was counted that no case has asked for
                                             * 어떤 케이스도 요청하지 않은 항목은 세지 않았다. */
{
    uint32_t i;

    for (i = 0; i < KW_I2C_FAIL_N; i++)
        if (P.stat[i] != 0u)
            return 0;
    return DATA->bus.irq_lock.locked == 0u && kw_sim_violations == 0u;
}

/* What the function `note` has seen: one character for each point, S B L P D R T Z(STOP) E.
 * 함수 `note`가 확인한 시점을 S B L P D R T Z(STOP) E 중 한 글자씩 기록한다. */
static char seen_[64];
static int nseen;
static uint8_t why_, bytes_[64];
static uint16_t got_, n_;
static uint32_t tok_;
static int (*act)(struct kw_i2c_frame *f, uint32_t ev);            /* NULL: ACK / NULL이면 ACK다. */
static int note(struct kw_i2c_frame *f, uint32_t ev)
{
    static const char names[] = "SBLPDRTZE";
    int i = 0;

    while (!(ev >> i & 1u))
        i++;
    CHECK(ev == 1u << i && DATA->bus.irq_lock.locked == 1u && f->port == &P && f->cmd != NULL && nseen < 63);
    seen_[nseen++] = names[i];
    seen_[nseen] = 0;
    why_ = f->why;
    got_ = f->got;
    n_ = f->n;
    tok_ = f->token;
    memcpy(bytes_, f->b, f->n);
    return act != NULL ? act(f, ev) : KW_I2C_T_ACK;
}
static void forget(void) { nseen = 0; seen_[0] = 0; }
static int saw(const char *what)            /* exactly these points since the last call
                                             * 마지막 호출 이후 정확히 이 시점들만 지났다. */
{
    int same = strcmp(seen_, what) == 0;

    if (!same)
        printf("points %s, not %s\n", seen_, what);
    nseen = 0;
    seen_[0] = 0;
    return same;
}

static void fresh(uint32_t cap)
{
    const struct kw_i2c_target as = { .addr = OUR };

    bench_reset(0, 0);
    nseen = q_n = sems = 0;
    seen_[0] = 0;
    act = NULL;
    memset(room, 0xEE, sizeof room);
    CHECK(kw_i2c_port_bind(&P, BUS, &as, room, cap) == KW_OK);
}
static void serve(const struct kw_i2c_unit *u, uint32_t cap)
{
    fresh(cap);
    CHECK(kw_i2c_port_attach(&P, &U, u, &P, 0) == KW_OK);
}
static void done_with(void)
{
    CHECK(quiet() && kw_i2c_port_unbind(&P) == KW_OK && BUS->state->refs == 0u);
    CHECK(kw_i2c_port_unbind(&P) == KW_ENOENT && kw_i2c_port_detach(&P, &U) == KW_ENOENT);
    CHECK(kw_i2c_port_attach(&P, &U, &(struct kw_i2c_unit){ .sub_len = 1 }, NULL, 0) == KW_EINVAL);
}
#define N(s)        ((int)sizeof(s) - 1)
#define PUT(s)      bench_put(OUR, s, N(s), 1)      /* START, the bytes, STOP: how many were acknowledged
                                                     * START, 바이트들, STOP 순으로 보내 ACK를 받은 수를 센다. */
#define PUTS(s)     bench_put(OUR, s, N(s), 0)      /* the same without STOP / STOP 없이 같은 작업을 한다. */
static uint8_t r_[40];
#define GET(n)      bench_get(OUR, r_, n)           /* START or repeated START, n bytes into r_, STOP
                                                     * START 또는 반복 START 뒤 n바이트를 r_에 받고 STOP을 보낸다. */
#define IS(s)       (memcmp(r_, s, (size_t)N(s)) == 0)

/* ---- rules -----------------------------------------------------------------------------------------------------------
 * 규칙 */
static uint8_t id[2], val[2], cells[8], items[3][2], var[4], fin[2], lenb[8], lall[6];
static const struct kw_i2c_cmd rules[] = {
    { .sub = 0x00, .flags = KW_I2C_C_R, .data = 2, .mem = id },
    { .sub = 0x01, .flags = KW_I2C_C_RW, .data = 2, .mem = val, .at = KW_I2C_AT_DATA | KW_I2C_AT_ERR, .fn = note },
    { .sub = 0x02, .flags = KW_I2C_C_W, .data = 1, .mem = var },
    { .sub = 0x10, .span = 7, .flags = KW_I2C_C_RW | KW_I2C_C_RUN, .mem = cells },
    { .sub = 0x20, .span = 2, .flags = KW_I2C_C_RW, .data = 2, .mem = items },
    { .sub = 0x30, .flags = KW_I2C_C_W | KW_I2C_C_VAR, .data = 4, .mem = var },
    { .sub = 0x31, .flags = KW_I2C_C_W | KW_I2C_C_AT_STOP, .data = 2, .mem = fin },
    { .sub = 0x40, .flags = KW_I2C_C_RW, .len = 1, .data = 8, .mem = lenb },
    { .sub = 0x41, .flags = KW_I2C_C_W | KW_I2C_C_LEN_ALL, .len = 1, .para = 2, .data = 6, .mem = lall },
    { .sub = 0x42, .flags = KW_I2C_C_W, .len = 2, .data = 8, .mem = lenb },
    { .sub = 0x43, .flags = KW_I2C_C_W, .len = 1, .data = 8, .at = KW_I2C_AT_DATA | KW_I2C_AT_STOP, .fn = note },
};
static const struct kw_i2c_unit rule_unit = { .cmds = rules, .n = sizeof rules / sizeof rules[0], .sub_len = 1 };

static void test_rules(void)
{
    serve(&rule_unit, 13);
    memcpy(id, "\x4B\x57", 2);
    CHECK(PUTS("\x00") == 1 && GET(2) == 2 && IS("\x4B\x57"));
    CHECK(PUTS("\x00") == 1 && GET(3) == 3 && IS("\x4B\x57\xFF"));                  /* behind the answer: 0xFF
         * 응답 뒤에는 0xFF가 온다. */
    CHECK(PUT("\x00\x01") == 1 && st(KW_I2C_FAIL_ACCESS) == 1u);
    CHECK(PUT("\x01\x34\x12") == 3 && memcmp(val, "\x34\x12", 2) == 0 && saw("D"));
    CHECK(PUT("\x01\x35\x13\x99") == 3 && st(KW_I2C_FAIL_LENGTH) == 1u && saw("DE") && why_ == KW_I2C_FAIL_LENGTH);
    CHECK(PUT("\x01\x77") == 2 && val[0] == 0x35 && st(KW_I2C_FAIL_LENGTH) == 1u && saw("E"));    /* half a value / 값의 절반 */
    CHECK(PUTS("\x01") == 1 && GET(2) == 2 && IS("\x35\x13") && GET(1) == 1 && IS("\x35"));      /* and alone, again
         * 다시 단독으로 처리한다. */
    CHECK(PUT("\x02\x07") == 2 && var[0] == 7 && PUTS("\x02") == 1 && GET(1) == 0);              /* write-only / 쓰기 전용 */
    CHECK(st(KW_I2C_FAIL_LENGTH) == 1u && st(KW_I2C_FAIL_ACCESS) == 1u);                       /* SUB alone; the read
         * SUB만 보낸 뒤 읽는다. */
    CHECK(PUT("\x05") == 0 && st(KW_I2C_FAIL_UNKNOWN) == 1u && GET(1) == 0 && st(KW_I2C_FAIL_UNKNOWN) == 1u);

    /* a run: from SUB on, any number up to its end
     * 연속 구간은 SUB부터 끝까지 임의의 개수를 허용한다. */
    CHECK(PUT("\x12\x02\x03\x04") == 4 && memcmp(cells, "\0\0\x02\x03\x04\0\0\0", 8) == 0);
    CHECK(PUT("\x17\x07\x08") == 2 && cells[7] == 7 && st(KW_I2C_FAIL_LENGTH) == 1u);
    CHECK(PUTS("\x13") == 1 && GET(6) == 6 && IS("\x03\x04\x00\x00\x07\xFF"));
    /* items: SUB chooses one
     * 여러 항목 중 SUB가 하나를 고른다. */
    CHECK(PUT("\x22\xA1\xA2") == 3 && items[2][0] == 0xA1 && items[2][1] == 0xA2 && items[1][1] == 0);
    CHECK(PUTS("\x22") == 1 && GET(2) == 2 && IS("\xA1\xA2"));

    memset(var, 0, sizeof var);
    CHECK(PUT("\x30") == 1 && var[0] == 0 && PUT("\x30\x01\x02") == 3 && var[1] == 2 && var[2] == 0);
    CHECK(PUT("\x30\x05\x06\x07\x08\x09") == 5 && var[3] == 8 && st(KW_I2C_FAIL_LENGTH) == 1u);
    /* at STOP: a frame that is too long, or broken, has written nothing
     * STOP 시점에 프레임이 너무 길거나 깨졌으면 아무것도 쓰지 않은 상태다. */
    CHECK(PUT("\x31\x01\x02\x03") == 3 && fin[0] == 0 && st(KW_I2C_FAIL_LENGTH) == 1u);
    CHECK(PUTS("\x31\x01\x02") == 3 && fin[0] == 0);
    bench_error();
    CHECK(fin[0] == 0 && st(KW_I2C_FAIL_ABORT) == 1u && PUT("\x31\x01\x02") == 3 && fin[1] == 2);

    /* LEN: what it counts, and the most that it may say
     * LEN이 세는 대상과 허용 최댓값 */
    CHECK(PUT("\x40\x03\x0A\x0B\x0C") == 5 && memcmp(lenb, "\x0A\x0B\x0C\0", 4) == 0);
    CHECK(PUT("\x40\x02\x01\x02\x03") == 4 && PUT("\x40\x09") == 1 && PUT("\x40\x02\x01") == 3);
    CHECK(st(KW_I2C_FAIL_LENGTH) == 3u && PUT("\x40\x00") == 2);
    CHECK(PUTS("\x40\x03") == 2 && GET(4) == 4 && IS("\x01\x02\x0C\xFF"));
    CHECK(PUT("\x40") == 1 && st(KW_I2C_FAIL_LENGTH) == 1u);                                   /* it ends before LEN
         * LEN 전에 끝난다. */
    CHECK(PUT("\x41\x04\xAA\xBB\x01\x02") == 6 && lall[0] == 1 && lall[1] == 2 && lall[2] == 0);
    CHECK(PUT("\x41\x01") == 1 && PUT("\x41\x09") == 1 && PUT("\x41\x02\xAA\xBB") == 4 && PUT("\x41\x02\xAA") == 3);
    CHECK(st(KW_I2C_FAIL_LENGTH) == 3u);
    CHECK(PUT("\x42\x00\x02\x21\x22") == 5 && lenb[1] == 0x22 && PUT("\x42\x01\x02") == 2 && st(KW_I2C_FAIL_LENGTH) == 1u);
    saw("");
    CHECK(PUT("\x43\x00") == 2 && saw("DZ"));                       /* no DATA: its point comes with the byte before
         * DATA가 없으면 바로 앞 바이트에서 해당 시점이 온다. */

    /* the address alone; an exchange that breaks inside SUB
     * 주소만 온 경우와 SUB 중간에 교환이 끊긴 경우 */
    CHECK(PUT("") == 0 && quiet());
    CHECK(bench_start(OUR, 0) == 1);
    bench_error();
    CHECK(st(KW_I2C_FAIL_ABORT) == 1u);
    done_with();
}

/* ---- count byte and PEC ----------------------------------------------------------------------------------------------
 * 개수 바이트와 PEC */
static const struct kw_i2c_cmd smbus[] = {
    { .sub = 0x01, .flags = KW_I2C_C_RW | KW_I2C_C_PEC, .data = 2, .mem = val },
    { .sub = 0x02, .flags = KW_I2C_C_RW | KW_I2C_C_PEC | KW_I2C_C_RCOUNT, .len = 1, .data = 4, .mem = lenb },
    { .sub = 0x03, .flags = KW_I2C_C_R | KW_I2C_C_RCOUNT, .data = 2, .mem = id },
    { .sub = 0x04, .flags = KW_I2C_C_W | KW_I2C_C_PEC | KW_I2C_C_VAR, .data = 4, .mem = var, .at = KW_I2C_AT_ERR, .fn = note },
    { .sub = 0x05, .flags = KW_I2C_C_W | KW_I2C_C_PEC, .at = KW_I2C_AT_DATA, .fn = note },
    { .sub = 0x06, .flags = KW_I2C_C_W | KW_I2C_C_PEC, .data = 2, .at = KW_I2C_AT_PARA | KW_I2C_AT_DATA, .fn = note },
};
static const struct kw_i2c_unit smbus_unit = { .cmds = smbus, .n = 6, .sub_len = 1 };

static uint8_t slow_pec(const uint8_t *b, int n)                    /* the definition, bit by bit / 정의대로 비트별로 계산한다. */
{
    uint32_t c = 0, k;

    while (n-- > 0)
        for (c ^= *b++, k = 0; k < 8u; k++)
            c = (c & 0x80u) ? (c << 1 ^ 0x107u) : c << 1;
    return (uint8_t)c;
}
static int put_pec(const uint8_t *b, int n, int wrong)              /* a write with its PEC: how many were acknowledged
     * PEC를 포함한 쓰기에서 ACK를 받은 수 */
{
    uint8_t f[16];

    f[0] = OUR << 1;
    memcpy(f + 1, b, (size_t)n);
    f[n + 1] = (uint8_t)(slow_pec(f, n + 1) ^ wrong);
    return bench_put(OUR, f + 1, n + 1, 1);
}
static int give_room(struct kw_i2c_frame *f, uint32_t ev)
{
    if (ev == KW_I2C_AT_PARA)
        kw_i2c_frame_recv(f, cells, sizeof cells);
    return KW_I2C_T_ACK;
}

static void test_checks(void)
{
    static const uint8_t check[] = "123456789";
    uint8_t w[12];
    int i;

    CHECK(kw_i2c_pec(0, check, 9) == 0xF4 && slow_pec(check, 9) == 0xF4);
    CHECK(kw_i2c_pec(kw_i2c_pec(0, check, 4), check + 4, 5) == 0xF4);
    serve(&smbus_unit, 12);
    CHECK(put_pec((const uint8_t *)"\x01\x34\x12", 3, 0) == 4 && val[0] == 0x34);
    CHECK(put_pec((const uint8_t *)"\x01\x35\x12", 3, 1) == 3 && val[0] == 0x34 && st(KW_I2C_FAIL_CHECK) == 1u);
    CHECK(PUT("\x01\x35\x12") == 3 && val[0] == 0x34 && st(KW_I2C_FAIL_LENGTH) == 1u);         /* none came
         * 아무것도 오지 않았다. */
    CHECK(PUTS("\x01") == 1 && GET(4) == 4 && IS("\x34\x12") && r_[3] == 0xFF);
    memcpy(w, "\x90\x01\x91\x34\x12", 5);
    CHECK(r_[2] == slow_pec(w, 5));
    CHECK(GET(3) == 3 && IS("\x34\x12"));                                                       /* the read alone
         * 읽기만 한다. */
    CHECK(r_[2] == slow_pec((const uint8_t *)"\x91\x34\x12", 3));
    /* block write, block read: the count byte does not count the PEC
     * 블록 쓰기와 블록 읽기의 개수 바이트는 PEC를 세지 않는다. */
    CHECK(put_pec((const uint8_t *)"\x02\x03\x0A\x0B\x0C", 5, 0) == 6 && memcmp(lenb, "\x0A\x0B\x0C", 3) == 0);
    CHECK(put_pec((const uint8_t *)"\x02\x05", 2, 0) == 1 && st(KW_I2C_FAIL_LENGTH) == 1u);
    CHECK(GET(6) == 6 && r_[0] == 4 && r_[1] == 0x0A && r_[3] == 0x0C);
    memcpy(w, "\x91", 1);
    memcpy(w + 1, r_, 5);
    CHECK(r_[5] == slow_pec(w, 6));
    CHECK(PUTS("\x03") == 1 && GET(4) == 4 && IS("\x02\x4B\x57\xFF"));
    /* DATA that STOP ends: nobody can refuse the last byte, but nothing is stored
     * STOP으로 DATA가 끝나면 마지막 바이트는 거부할 수 없지만 아무것도 저장하지 않는다. */
    memset(var, 0, sizeof var);
    for (i = 0; i < 4; i++) {
        CHECK(put_pec((const uint8_t *)"\x04\x01\x02\x03", 1 + i, 0) == 2 + i && var[2] == (i == 3 ? 3 : 0));
        CHECK(put_pec((const uint8_t *)"\x04\x05\x06\x07", 1 + i, 1) == 2 + i && var[0] == (i > 0 ? 1 : 0));
        CHECK(st(KW_I2C_FAIL_CHECK) == 1u && saw("E"));
    }
    CHECK(PUT("\x04") == 1 && st(KW_I2C_FAIL_LENGTH) == 1u && saw("E"));
    CHECK(put_pec((const uint8_t *)"\x05", 1, 0) == 2 && saw("D") && put_pec((const uint8_t *)"\x05", 1, 1) == 1);
    CHECK(st(KW_I2C_FAIL_CHECK) == 1u && saw(""));
    /* the rule cannot check what went elsewhere
     * 다른 곳으로 간 데이터는 규칙이 검사할 수 없다. */
    act = give_room;
    CHECK(put_pec((const uint8_t *)"\x06\x01\x02", 3, 0) == 3 && st(KW_I2C_FAIL_CHECK) == 1u && saw("P"));
    done_with();
}

/* ---- points ----------------------------------------------------------------------------------------------------------
 * 처리 시점 */
static const struct kw_i2c_cmd points[] = {
    { .sub = 0x00, .flags = KW_I2C_C_W, .at = ALL, .fn = note },
    { .sub = 0x01, .flags = KW_I2C_C_RW, .len = 1, .para = 2, .data = 2, .at = ALL, .fn = note },
    { .sub = 0x02, .flags = KW_I2C_C_R, .at = ALL, .fn = note },
    { .sub = 0x03, .flags = KW_I2C_C_W, .para = 1, .data = 4, .at = ALL & ~KW_I2C_AT_BYTE, .fn = note },
    { .sub = 0x04, .flags = KW_I2C_C_W | KW_I2C_C_VAR, .para = 1, .data = 100, .at = ALL & ~KW_I2C_AT_BYTE, .fn = note },
};
static const struct kw_i2c_unit point_unit = { .cmds = points, .n = 5, .sub_len = 1 };
static const struct kw_i2c_cmd raw_cmd = { .flags = KW_I2C_C_RW, .at = ALL, .fn = note };
static const struct kw_i2c_unit raw_unit = { .any = &raw_cmd, .sub_len = 0 };

static uint32_t at_, at_count;              /* refuse or hold at this point, the at_count-th time
                                             * 이 시점이 at_count번째 왔을 때 거부하거나 클록을 잡는다. */
static int answer_;
static int answer_at(struct kw_i2c_frame *f, uint32_t ev)
{
    if (ev == KW_I2C_AT_LEN && f->l != 0u)
        kw_i2c_frame_set(f, 2, f->len);
    return ev == at_ && at_count-- == 0u ? answer_ : KW_I2C_T_ACK;
}
static uint32_t set_p, set_d;
static int more(struct kw_i2c_frame *f, uint32_t ev)
{
    const uint8_t *para = kw_i2c_frame_para(f);

    if (ev == KW_I2C_AT_PARA && f->p == 1u)
        kw_i2c_frame_set(f, para[0], 0);                            /* para[0] says how many there are, itself included
             * para[0]이 자신을 포함한 개수를 나타낸다. */
    else if (ev == KW_I2C_AT_PARA)
        kw_i2c_frame_set(f, 0, para[f->p - 1u]);                    /* PARA is in: 0 cannot shorten it
             * PARA를 이미 받았으므로 0으로 줄일 수 없다. */
    else if (ev == KW_I2C_AT_DATA && f->got == 1u)
        kw_i2c_frame_set(f, 9, 3);                                  /* DATA has begun: only d changes
             * DATA가 시작되어 d만 바뀐다. */
    else if (ev == KW_I2C_AT_STOP) {
        set_p = f->p;
        set_d = f->d;
        CHECK(kw_i2c_frame_data(f) == f->b + 1 + 1 + f->p && kw_i2c_frame_room(f) == f->b + f->n);
    }
    return KW_I2C_T_ACK;
}
static int shorter(struct kw_i2c_frame *f, uint32_t ev)
{
    if (ev == KW_I2C_AT_BYTE && f->byte == 0xFFu)                   /* a byte that ends DATA / DATA를 끝내는 바이트 */
        kw_i2c_frame_set(f, 0, f->got);
    else if (ev == KW_I2C_AT_LEN && f->l != 0u)
        kw_i2c_frame_set(f, 2, 200);
    return KW_I2C_T_ACK;
}

static void test_points(void)
{
    static const struct { uint32_t at, nth; const char *points; int acked; } refuse[] = {
        { KW_I2C_AT_SUB, 0, "SE", 0 }, { KW_I2C_AT_BYTE, 0, "SBE", 1 }, { KW_I2C_AT_LEN, 0, "SBLE", 1 },
        { KW_I2C_AT_BYTE, 2, "SBLBBE", 3 }, { KW_I2C_AT_PARA, 0, "SBLBBPE", 3 }, { KW_I2C_AT_BYTE, 3, "SBLBBPBE", 4 },
        { KW_I2C_AT_DATA, 0, "SBLBBPBBDE", 5 },
    };
    uint32_t i;

    /* the order, and points of empty parts
     * 처리 순서와 비어 있는 부분의 처리 시점 */
    serve(&point_unit, 40);
    CHECK(PUT("\x00") == 1 && saw("SLPDZ"));
    CHECK(PUT("\x00\x01") == 1 && saw("SLPDE") && why_ == KW_I2C_FAIL_LENGTH && st(KW_I2C_FAIL_LENGTH) == 1u);
    act = answer_at;
    CHECK(PUT("\x01\x02\x11\x12\x21\x22") == 6 && saw("SBLBBPBBDZ") && got_ == 2 && n_ == 7);
    CHECK(memcmp(bytes_, "\x90\x01\x02\x11\x12\x21\x22", 7) == 0);
    CHECK(PUTS("\x01\x02\x11\x12") == 4 && saw("SBLBBP") && GET(2) == 2 && saw("RTZ") && got_ == 0 && r_[0] == 0xFF);
    CHECK(memcmp(bytes_, "\x90\x01\x02\x11\x12\x91", 6) == 0 && n_ == 6);
    CHECK(PUTS("\x01\x02\x11") == 3 && saw("SBLB"));
    bench_error();
    CHECK(saw("E") && why_ == KW_I2C_FAIL_ABORT && st(KW_I2C_FAIL_ABORT) == 1u && n_ == 4);
    CHECK(PUTS("\x02") == 1 && saw("SLP") && GET(1) == 1 && saw("RTZ"));
    CHECK(PUT("\x02\x01") == 1 && saw("SLPE") && why_ == KW_I2C_FAIL_ACCESS && st(KW_I2C_FAIL_ACCESS) == 1u);
    /* a refusal at each point: that byte is refused, and all that follow
     * 각 시점에서 거부하면 해당 바이트와 뒤의 모든 바이트도 거부된다. */
    for (i = 0; i < sizeof refuse / sizeof refuse[0]; i++) {
        at_ = refuse[i].at;
        at_count = refuse[i].nth;
        answer_ = i % 2u ? KW_I2C_T_NACK : i % 3u ? KW_EINVAL : 3;  /* 3: no result of a function
             * 3은 함수의 결과로 나올 수 없다. */
        CHECK(PUTS("\x01\x02\x11\x12\x21\x22") == refuse[i].acked && bench_write(0x55) == 0);
        bench_stop_condition();
        CHECK(saw(refuse[i].points) && why_ == KW_I2C_FAIL_REFUSED && st(KW_I2C_FAIL_REFUSED) == 1u);
    }
    at_ = KW_I2C_AT_READ;
    at_count = 0;
    CHECK(PUTS("\x02") == 1 && GET(1) == 0 && saw("SLPRE") && st(KW_I2C_FAIL_REFUSED) == 1u);
    at_ = KW_I2C_AT_STOP;
    at_count = 0;
    answer_ = KW_I2C_T_NACK;
    CHECK(PUT("\x02") == 1 && saw("SLPZ") && (at_count = 0, PUT("\x00")) == 1 && saw("SLPDZ"));
    CHECK(st(KW_I2C_FAIL_REFUSED) == 2u);                           /* counted: nobody can refuse a byte any more
         * 이미 셌으므로 이제 아무도 바이트를 거부할 수 없다. */

    /* parts that the function makes longer: the point comes again
     * 함수가 부분의 길이를 늘리면 같은 처리 시점이 다시 온다. */
    act = more;
    CHECK(PUT("\x03\x04\x01\x02\x01\x07\x08\x09") == 8 && saw("SLPPDDZ") && set_p == 4u && set_d == 3u && got_ == 3);
    CHECK(PUT("\x03\x04\x01\x02\x00") == 5 && saw("SLPPDZ") && got_ == 0);
    CHECK(PUT("\x03\x04\x01") == 3 && saw("SLPE") && st(KW_I2C_FAIL_LENGTH) == 1u);
    act = shorter;
    CHECK(PUT("\x01\x02\x11\x12\x21\xFF") == 6 && saw("SBLBBPBBDZ") && got_ == 2);
    CHECK(PUT("\x01\x02\x11\x12\xFF\x21") == 5 && saw("SBLBBPBDE") && st(KW_I2C_FAIL_LENGTH) == 1u);

    /* the room of the port is full: NACK at the byte that does not fit
     * 포트 공간이 가득 차서 들어가지 않는 바이트에 NACK를 보낸다. */
    act = answer_at;
    at_ = 0;
    CHECK(kw_i2c_port_unbind(&P) == KW_OK);
    serve(&point_unit, 6);
    act = answer_at;
    CHECK(PUT("\x01\x02\x11\x12\x21\x22") == 5 && saw("SBLBBPBE") && st(KW_I2C_FAIL_LENGTH) == 1u);
    CHECK(PUTS("\x01\x01\x11\x12") == 4 && GET(1) == 1 && saw("SBLBBPRTZ"));                      /* DEV+R just fits
         * DEV+R이 딱 맞게 들어간다. */
    CHECK(PUT("\x03\x11\x21\x22\x23\x24") == 5 && saw("SLPE") && st(KW_I2C_FAIL_LENGTH) == 1u);
    CHECK(PUT("\x04\x11\x21\x22\x23") == 5 && saw("SLPZ") && got_ == 3);
    CHECK(kw_i2c_port_unbind(&P) == KW_OK);
    serve(&point_unit, 5);
    act = answer_at;
    CHECK(PUTS("\x01\x01\x11\x12") == 4 && GET(1) == 0 && saw("SBLBBPE") && st(KW_I2C_FAIL_LENGTH) == 1u);
    CHECK(kw_i2c_port_unbind(&P) == KW_OK);
    serve(&point_unit, 2);
    CHECK(PUT("\x03\x11") == 1 && saw("SLE") && st(KW_I2C_FAIL_LENGTH) == 1u);
    done_with();

    /* no SUB at all: s = p = d = 0
     * SUB가 전혀 없으므로 s = p = d = 0이다. */
    serve(&raw_unit, 8);
    CHECK(PUT("") == 0 && saw("SLPDZ"));                            /* the address alone is a frame here
         * 여기서는 주소만으로 프레임이 된다. */
    CHECK(PUT("\x01") == 0 && saw("SLPDE") && st(KW_I2C_FAIL_LENGTH) == 1u);
    CHECK(GET(1) == 1 && saw("SRTZ") && memcmp(bytes_, "\x91", 1) == 0 && n_ == 1);
    done_with();
}

/* ---- DATA into memory of the function; answers in pieces -------------------------------------------------------------
 * DATA를 함수의 메모리에 넣고 응답을 나눠서 보낸다. */
static uint8_t pool[64];
static uint32_t chunk;
static int pages(struct kw_i2c_frame *f, uint32_t ev)
{
    if (ev == KW_I2C_AT_PARA || (ev == KW_I2C_AT_DATA && f->got < f->d && chunk != 0u))
        kw_i2c_frame_recv(f, pool + f->got, chunk);
    if (ev == KW_I2C_AT_PARA && chunk == 0u)
        kw_i2c_frame_recv(f, pool, 2);
    return KW_I2C_T_ACK;
}
static int longer(struct kw_i2c_frame *f, uint32_t ev)              /* DATA grows, and goes on in the same room
     * DATA가 커지며 같은 공간에서 이어진다. */
{
    if (ev == KW_I2C_AT_PARA)
        kw_i2c_frame_recv(f, pool, 10);
    else if (ev == KW_I2C_AT_DATA && f->d == 4u)
        kw_i2c_frame_set(f, 1, 9);
    return KW_I2C_T_ACK;
}
static uint8_t piece[4];
static uint32_t given, per;
static int pieces(struct kw_i2c_frame *f, uint32_t ev)
{
    uint32_t i;

    if (ev != KW_I2C_AT_READ && ev != KW_I2C_AT_TX)
        return KW_I2C_T_ACK;
    if (ev == KW_I2C_AT_READ)
        given = 0;
    CHECK(f->got == given);
    if (given >= 7u)
        return given == 7u ? KW_I2C_T_NACK : KW_I2C_T_ACK;
    for (i = 0; i < per; i++)
        piece[i] = (uint8_t)(0x70u + given++);
    kw_i2c_frame_send(f, piece, per);
    return KW_I2C_T_ACK;
}
static int refreshed(struct kw_i2c_frame *f, uint32_t ev)           /* changes what the rule then sends
     * 이후 규칙이 보내는 내용을 바꾼다. */
{
    if (ev == KW_I2C_AT_READ)
        ((uint8_t *)f->cmd->mem)[0]++;
    return KW_I2C_T_ACK;
}
static const struct kw_i2c_cmd live_cmds[] = {
    { .sub = 0x01, .flags = KW_I2C_C_R, .data = 2, .mem = val, .at = KW_I2C_AT_READ, .fn = note },
};
static const struct kw_i2c_unit live_unit = { .cmds = live_cmds, .n = 1, .sub_len = 1 };

static void test_parts(void)
{
    serve(&point_unit, 5);
    act = pages;
    for (chunk = 1; chunk < 6u; chunk++) {
        memset(pool, 0, sizeof pool);
        CHECK(PUT("\x04\x11\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0A") == 12 && got_ == 10);
        CHECK(memcmp(pool, "\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0A", 11) == 0 && n_ == 3);
        forget();
    }
    chunk = 0;                                                      /* the room is full, and there is no other
         * 공간이 가득 찼고 다른 공간은 없다. */
    CHECK(PUT("\x04\x11\x01\x02\x03") == 3 && saw("SLPDE") && st(KW_I2C_FAIL_LENGTH) == 1u);
    chunk = 4;                                                      /* DATA is complete where the room ends: one call
         * 공간 끝에서 DATA가 완료되므로 한 번만 호출한다. */
    CHECK(PUT("\x03\x11\x01\x02\x03\x04") == 6 && saw("SLPDZ"));
    act = longer;
    CHECK(PUT("\x03\x11\x01\x02\x03\x04\x05\x06\x07\x08\x09") == 11 && saw("SLPDDZ") && got_ == 9);
    CHECK(memcmp(pool, "\x01\x02\x03\x04\x05\x06\x07\x08\x09", 9) == 0);
    act = pieces;
    for (per = 1; per < 5u; per++) {
        CHECK(PUTS("\x02") == 1 && GET(9) == 9);
        CHECK(IS("\x70\x71\x72\x73\x74\x75\x76") && r_[8] == (per == 2 || per == 4 ? 0xFF : per == 3 ? 0x78 : 0xFF));
        forget();
    }
    memset(P.stat, 0, sizeof P.stat);
    done_with();
    serve(&live_unit, 5);
    act = refreshed;
    val[0] = 0x10;
    CHECK(PUTS("\x01") == 1 && GET(1) == 1 && r_[0] == 0x11 && GET(1) == 1 && r_[0] == 0x12);
    done_with();
}

/* ---- frames that a repeated START ends -------------------------------------------------------------------------------
 * 반복 START가 끝내는 프레임 */
static void test_restart(void)
{
    serve(&point_unit, 20);
    act = answer_at;
    at_ = 0;
    CHECK(PUTS("\x02") == 1 && bench_start(0x33, 0) == 0 && saw("SLP"));        /* to another device: it stays open
         * 다른 장치로 가면 열린 채 남는다. */
    bench_stop_condition();
    CHECK(saw("") && PUT("\x00") == 1 && saw("ZSLPDZ"));                        /* until the next START for us
         * 우리에게 오는 다음 START까지 */
    CHECK(PUTS("\x02") == 1 && bench_start(0x33, 0) == 0 && bench_start(OUR, 1) == 1 && saw("SLPRT"));    /* or goes on
         * 또는 계속된다. */
    CHECK(bench_read(0) == 0xFF);
    bench_stop_condition();
    CHECK(saw("Z") && PUTS("\x02") == 1 && PUTS("\x00") == 1 && saw("SLPZSLPD"));                      /* a second write
         * 두 번째 쓰기 */
    bench_stop_condition();
    CHECK(saw("Z") && PUTS("\x02") == 1 && bench_start(0x33, 0) == 0);
    bench_stop_condition();
    CHECK(GET(1) == 1 && saw("SLPZRTZ") && n_ == 1);                            /* a new START: the read is alone
         * 새 START가 와서 읽기는 단독이다. */
    CHECK(PUTS("\x01\x01\x11\x12\x21") == 5 && saw("SBLBBPBD") && GET(1) == 1 && saw("ZRTZ"));          /* DATA came
         * DATA가 왔다. */
    CHECK(PUTS("\x00") == 1 && GET(1) == 0 && saw("SLPDZE") && st(KW_I2C_FAIL_ACCESS) == 1u);
    done_with();
}

/* ---- who gets the frame ----------------------------------------------------------------------------------------------
 * 프레임을 맡는 쪽 */
static int passes(struct kw_i2c_frame *f, uint32_t ev) { (void)f; return ev == KW_I2C_AT_SUB ? KW_I2C_F_PASS : KW_I2C_T_ACK; }
static int only_reads(struct kw_i2c_frame *f, uint32_t ev)
{
    return ev == KW_I2C_AT_SUB && f->s == 0u && !(f->b[0] & 1u) ? KW_I2C_F_PASS : KW_I2C_T_ACK;
}
static uint32_t sub_, idx_, s_;
static int names_it(struct kw_i2c_frame *f, uint32_t ev)
{
    if (ev == KW_I2C_AT_SUB) {
        sub_ = f->sub;
        idx_ = f->idx;
        s_ = f->s;
    }
    return KW_I2C_T_ACK;
}

static void test_units(void)
{
    static const struct kw_i2c_cmd one[] = {
        { .sub = 0x10, .flags = KW_I2C_C_RW, .data = 1, .mem = var },
        { .sub = 0x20, .span = 3, .flags = KW_I2C_C_RW, .data = 1, .mem = cells },
    }, second[] = {
        { .sub = 0x18, .flags = KW_I2C_C_RW, .data = 1, .mem = var + 1 },
        { .sub = 0x23, .span = 4, .flags = KW_I2C_C_RW, .data = 1, .mem = lenb },
    }, front[] = { { .sub = 0x10, .flags = KW_I2C_C_RW, .data = 1, .at = KW_I2C_AT_SUB, .mem = var + 2, .fn = note } },
       wide[] = { { .sub = 0x30010203u, .span = 1, .flags = KW_I2C_C_RW, .at = ALL, .fn = note } },
       le[] = { { .sub = 0x4431u, .flags = KW_I2C_C_RW, .at = ALL, .fn = note } };
    static const struct kw_i2c_cmd any1 = { .flags = KW_I2C_C_RW, .at = ALL, .fn = note };
    static const struct kw_i2c_unit u_one = { .cmds = one, .n = 2, .sub_len = 1 }, u_second = { .cmds = second, .n = 2, .sub_len = 1 },
        u_front = { .cmds = front, .n = 1, .sub_len = 1 }, u_any = { .any = &any1, .sub_len = 1 },
        u_wide = { .cmds = wide, .n = 1, .sub_len = 4 }, u_le = { .cmds = le, .n = 1, .sub_len = 2, .flags = KW_I2C_U_SUB_LE };
    static struct kw_i2c_use u4;

    fresh(20);
    CHECK(bench_start(OUR, 0) == 0 && bench_start(OUR, 1) == 0);                        /* no unit yet: the address is refused
         * 아직 유닛이 없어 주소를 거부한다. */
    bench_stop_condition();
    CHECK(st(KW_I2C_FAIL_UNKNOWN) == 2u);
    CHECK(kw_i2c_port_attach(&P, &U, &u_one, NULL, 0) == KW_OK && kw_i2c_port_attach(&P, &U, &u_one, NULL, 1) == KW_EBUSY);
    CHECK(kw_i2c_port_attach(&P, &U2, &u_second, NULL, 0) == KW_EEXIST);                /* 0x23 / 하위 주소 0x23 */
    CHECK(kw_i2c_port_attach(&P, &U2, &u_front, NULL, 0) == KW_EEXIST && kw_i2c_port_detach(&P, &U2) == KW_ENOENT);
    CHECK(kw_i2c_port_attach(&P, &U2, &u_front, NULL, 1) == KW_OK);
    CHECK(PUT("\x10\x55") == 2 && var[2] == 0x55 && var[0] != 0x55 && saw("S"));
    act = passes;
    CHECK(PUT("\x10\x56") == 2 && var[2] == 0x55 && var[0] == 0x56 && saw("S"));        /* passed on / 다음으로 넘겼다. */
    CHECK(kw_i2c_port_detach(&P, &U2) == KW_OK && PUT("\x10\x57") == 2 && var[0] == 0x57 && saw(""));
    CHECK(kw_i2c_port_attach(&P, &U2, &u_second, NULL, 1) == KW_OK && PUT("\x23\x58") == 2 && lenb[0] == 0x58);
    CHECK(PUT("\x22\x59") == 2 && cells[2] == 0x59 && PUT("\x27\x5B") == 2 && lenb[4] == 0x5B);
    CHECK(PUT("\x28") == 0 && st(KW_I2C_FAIL_UNKNOWN) == 1u);
    /* `any`: whatever the tables have not
     * `any`는 표에 없는 모든 항목이다. */
    CHECK(kw_i2c_port_attach(&P, &U3, &u_any, NULL, 0) == KW_OK);
    act = names_it;
    CHECK(PUT("\x29") == 1 && sub_ == 0x29u && idx_ == 0x29u && s_ == 1u && PUT("\x10\x5A") == 2 && var[0] == 0x5A);
    act = passes;
    forget();
    CHECK(PUT("\x29") == 0 && saw("S") && st(KW_I2C_FAIL_UNKNOWN) == 1u);
    CHECK(kw_i2c_port_detach(&P, &U3) == KW_OK);
    /* longer sub-addresses: a unit with a shorter one is asked first, whoever came first
     * 긴 하위 주소의 경우 등록 순서와 관계없이 하위 주소가 더 짧은 유닛에 먼저 묻는다. */
    CHECK(kw_i2c_port_detach(&P, &U) == KW_OK && kw_i2c_port_detach(&P, &U2) == KW_OK);
    CHECK(kw_i2c_port_attach(&P, &U, &u_wide, NULL, 0) == KW_OK && kw_i2c_port_attach(&P, &U2, &u_le, NULL, 0) == KW_OK);
    CHECK(kw_i2c_port_attach(&P, &U3, &u_one, NULL, 0) == KW_OK);
    act = names_it;
    CHECK(PUT("\x30\x01\x02\x04") == 4 && sub_ == 0x30010204u && idx_ == 1u && s_ == 4u && saw("SLPDZ"));
    CHECK(PUT("\x31\x44") == 2 && sub_ == 0x4431u && s_ == 2u && saw("SLPDZ") && PUT("\x21\x61") == 2 && cells[1] == 0x61);
    CHECK(PUT("\x30\x01\x02\x05") == 3 && st(KW_I2C_FAIL_UNKNOWN) == 1u && PUT("\x30\x01") == 2 && st(KW_I2C_FAIL_LENGTH) == 1u);
    /* a unit without a SUB passes the writes on, and has the reads that come alone
     * SUB 없는 유닛이 쓰기는 넘기고 단독으로 오는 읽기는 맡는다. */
    CHECK(kw_i2c_port_attach(&P, &u4, &raw_unit, NULL, 0) == KW_OK);
    act = only_reads;
    cells[0] = 0x71;
    CHECK(PUTS("\x20") == 1 && saw("S") && GET(1) == 1 && r_[0] == 0x71 && saw(""));
    CHECK(GET(1) == 1 && r_[0] == 0xFF && saw("SRTZ"));
    act = passes;
    CHECK(GET(1) == 1 && r_[0] == 0x71 && saw("S"));                                    /* the command of the last write
         * 마지막 쓰기의 명령 */
    CHECK(kw_i2c_port_detach(&P, &U3) == KW_OK && GET(1) == 0 && saw("S") && st(KW_I2C_FAIL_UNKNOWN) == 1u);
    done_with();
}

static void test_refused_units(void)
{
    static struct kw_i2c_cmd c[2];
    static struct kw_i2c_unit u = { .cmds = c, .n = 2, .sub_len = 1 };
    static const struct kw_i2c_target general = { .addr = 0x20, .mask = 0x3, .flags = KW_I2C_TGT_GENCALL };
    const struct kw_i2c_target as = { .addr = OUR };
    const struct kw_i2c_cmd good[2] = { { .sub = 4, .span = 2, .flags = KW_I2C_C_RW, .data = 4, .mem = cells }, { .sub = 7 } };
    int i;

    CHECK(kw_i2c_port_bind(&P, BUS, &as, NULL, 8) == KW_EINVAL && kw_i2c_port_bind(&P, BUS, &as, room, 1) == KW_EINVAL);
    CHECK(kw_i2c_port_bind(&P, BUS, &as, room, 0x10000) == KW_EINVAL);
    static struct kw_i2c_port unused;
    CHECK(kw_i2c_port_bind(&unused, &kw_dev_clks, &as, room, 8) == KW_EINVAL);
    CHECK(kw_i2c_port_bind(NULL, BUS, &as, room, 8) == KW_EINVAL);
    CHECK(kw_i2c_port_bind(&unused, BUS, NULL, room, 8) == KW_EINVAL);
    CHECK(unused.bus == NULL && unused.f.b == NULL);
    CHECK(kw_i2c_port_bind(&P, BUS, &(struct kw_i2c_target){ .addr = 0x148 }, room, 8) == KW_EINVAL);
    fresh(7);                                                       /* DEV+W SUB DEV+R and 4 bytes / DEV+W SUB DEV+R과 4바이트 */
    for (i = 0; i < 14; i++) {
        memcpy(c, good, sizeof c);
        u.sub_len = 1;
        u.any = NULL;
        switch (i) {
        case 1: c[1].sub = 6; break;                                /* overlap / 겹침 */
        case 2: c[1].sub = 3; break;
        case 3: c[0].data = 5; break;                               /* more than the room of the port / 포트의 공간보다 크다. */
        case 4: c[0].flags |= KW_I2C_C_PEC; break;
        case 5: c[0].flags |= KW_I2C_C_RCOUNT; break;
        case 6: c[1].len = 3; break;
        case 7: c[1].at = KW_I2C_AT_STOP; break;                    /* no function / 함수 없음 */
        case 8: u.sub_len = 5; break;
        case 9: c[1] = (struct kw_i2c_cmd){ .sub = 7, .flags = KW_I2C_C_LEN_ALL, .len = 1, .at = KW_I2C_AT_LEN, .fn = note }; break;
        case 10: c[1].flags = KW_I2C_C_RCOUNT; c[1].data = 256; break;
        case 11: u.any = c; break;                                  /* memory for every SUB / 모든 SUB용 메모리 */
        case 12: c[1].flags = KW_I2C_C_RUN | KW_I2C_C_PEC; c[1].span = 0xFFFE; break;
        case 13: c[1].flags = KW_I2C_C_RUN; c[1].span = 0xFFFF; break;
        default: break;
        }
        CHECK(kw_i2c_port_attach(&P, &U, &u, NULL, 0) == (i == 0 ? KW_OK : KW_EINVAL));
        CHECK(kw_i2c_port_detach(&P, &U) == (i == 0 ? KW_OK : KW_ENOENT));
    }
    done_with();
    CHECK(kw_i2c_port_attach(&(struct kw_i2c_port){ 0 }, &U, &rule_unit, NULL, 0) == KW_EINVAL);
    CHECK(kw_i2c_port_held(&(struct kw_i2c_port){ 0 }) == 0u && kw_i2c_frame_reply(&(struct kw_i2c_port){ 0 }, 1, 0) == KW_ENOENT);
    /* a group of addresses and the general call: b[0] is what stood on the bus
     * 주소 그룹과 일반 호출에서 b[0]은 버스에 실린 그대로다. */
    bench_reset(0, 0);
    act = NULL;
    forget();
    CHECK(kw_i2c_port_bind(&P, BUS, &general, room, 8) == KW_OK && kw_i2c_port_attach(&P, &U, &raw_unit, NULL, 0) == KW_OK);
    CHECK(bench_put(0x22, "", 0, 1) == 0 && bytes_[0] == 0x44 && bench_put(0x00, "", 0, 1) == 0 && bytes_[0] == 0x00);
    forget();
    done_with();
}

/* ---- holds -----------------------------------------------------------------------------------------------------------
 * 클록 유지 */
enum { H_ACK, H_NACK, H_TIME, H_ERROR, H_UNBIND, H_DETACH, H_AGAIN, H_KINDS };
static int how;
static uint32_t stale;
static void thread(void)                    /* what happens while the clock is held / 클록을 잡고 있는 동안 일어나는 일 */
{
    uint32_t t = kw_i2c_port_held(&P);

    CHECK(t != 0u && t == tok_ && kw_i2c_frame_reply(&P, t + 1u, 0) == KW_ENOENT && kw_i2c_frame_reply(&P, t, 1) == KW_EINVAL);
    CHECK(kw_i2c_port_held(&P) == t && DATA->bus.irq_lock.locked == 0u);
    stale = t;
    switch (how) {
    case H_NACK:   CHECK(kw_i2c_frame_reply(&P, t, KW_EIO) == KW_OK); break;
    case H_TIME:   bench_pass_ms(KW_CFG_I2C_TARGET_HOLD_MS + 5); break;
    case H_ERROR:  bench_error(); break;
    case H_UNBIND: CHECK(kw_i2c_port_unbind(&P) == KW_OK); break;
    case H_DETACH: CHECK(kw_i2c_port_detach(&P, &U) == KW_OK); break;
    case H_AGAIN:  at_ = ALL; at_count = 0;     /* the next point holds, too
                                                 * 다음 시점에서도 클록을 잡는다. */ /* fall through */
    default:       CHECK(kw_i2c_frame_reply(&P, t, KW_I2C_T_ACK) == KW_OK); break;
    }
    CHECK(kw_i2c_frame_reply(&P, t, KW_I2C_T_ACK) == KW_ENOENT && kw_i2c_port_held(&P) == 0u);
}
static int hold_at(struct kw_i2c_frame *f, uint32_t ev)
{
    if (ev == KW_I2C_AT_LEN && f->l != 0u)
        kw_i2c_frame_set(f, 2, f->len);
    if ((ev & at_) && !(ev & (KW_I2C_AT_STOP | KW_I2C_AT_ERR)) && at_count-- == 0u) {
        if (at_ != ALL)
            at_ = 0;
        return KW_I2C_T_HOLD;
    }
    return KW_I2C_T_ACK;
}

static void test_holds(void)
{
    /* the bytes acknowledged up to the hold, the points before it, and those that the reply runs at the same byte
     * 클록을 잡기 전까지 ACK를 보낸 바이트, 그전까지의 처리 시점, 같은 바이트에서 응답이 처리하는 시점들 */
    static const struct { uint32_t at, nth; const char *before, *due, *rest; int acked; } w[] = {
        { KW_I2C_AT_SUB,  0, "S", "", "BLBBPBBDZ", 0 },   { KW_I2C_AT_BYTE, 0, "SB", "L", "BBPBBDZ", 1 },
        { KW_I2C_AT_LEN,  0, "SBL", "", "BBPBBDZ", 1 },   { KW_I2C_AT_BYTE, 2, "SBLBB", "P", "BBDZ", 3 },
        { KW_I2C_AT_PARA, 0, "SBLBBP", "", "BBDZ", 3 },   { KW_I2C_AT_BYTE, 4, "SBLBBPBB", "D", "Z", 5 },
        { KW_I2C_AT_DATA, 0, "SBLBBPBBD", "", "Z", 5 },
    };
    static const uint8_t frame[] = "\x01\x02\x11\x12\x21\x22";
    char want[32];
    uint32_t i;
    int n;

    for (i = 0; i < sizeof w / sizeof w[0]; i++)
        for (how = 0; how < H_KINDS; how++) {
            int again = how == H_AGAIN && w[i].due[0] != 0, ok = how == H_ACK || (how == H_AGAIN && !again);

            if (how == H_AGAIN && !again)
                continue;                                           /* nothing more is due at this byte
                     * 이 바이트에서 더 처리할 시점이 없다. */
            serve(&point_unit, 20);
            act = hold_at;
            at_ = w[i].at;
            at_count = w[i].nth;
            bench_on_hold = thread;
            n = PUTS("\x01\x02\x11\x12\x21\x22");
            if (how == H_ERROR)
                CHECK(n <= w[i].acked + 1);                         /* that byte was broken off / 그 바이트가 중간에 끊겼다. */
            else
                CHECK(n == (ok ? 6 : w[i].acked));
            bench_on_hold = NULL;
            at_ = 0;
            bench_stop_condition();
            snprintf(want, sizeof want, "%s%s%s", w[i].before, ok ? w[i].due : again ? (char[]){ w[i].due[0], 0 } : "",
                     ok ? w[i].rest : how == H_UNBIND || how == H_DETACH ? "" : "E");
            CHECK(saw(want));
            CHECK(kw_i2c_frame_reply(&P, stale, KW_I2C_T_ACK) == KW_ENOENT);
            if (how == H_UNBIND) {
                CHECK(BUS->state->refs == 0u && PUT("\x00") == 0);
                continue;
            }
            CHECK(st(KW_I2C_FAIL_REFUSED) == (how == H_NACK || again) && st(KW_I2C_FAIL_ABORT) == (how == H_TIME || how == H_ERROR));
            if (how == H_DETACH) {
                CHECK(PUT("\x00") == 0 && st(KW_I2C_FAIL_UNKNOWN) == 1u);
            } else {
                act = answer_at;
                CHECK(bench_put(OUR, frame, 6, 1) == 6 && saw("SBLBBPBBDZ"));                    /* the next frame is whole
                     * 다음 프레임은 온전하다. */
            }
            done_with();
        }

    /* a read: before the ACK of DEV+R, and for the next piece
     * 읽기에서는 DEV+R에 ACK를 보내기 전과 다음 조각을 위해 클록을 잡는다. */
    for (how = 0; how <= H_DETACH; how++) {
        serve(&point_unit, 20);
        act = hold_at;
        at_ = KW_I2C_AT_READ;
        at_count = 0;
        CHECK(PUTS("\x02") == 1);
        bench_on_hold = thread;
        n = GET(1);
        CHECK(n == (how == H_ACK) || how == H_ERROR);
        CHECK(saw(how == H_ACK ? "SLPRTZ" : how == H_UNBIND || how == H_DETACH ? "SLPR" : "SLPRE"));
        if (how != H_UNBIND) {
            CHECK(st(KW_I2C_FAIL_REFUSED) == (how == H_NACK) && st(KW_I2C_FAIL_ABORT) == (how == H_TIME || how == H_ERROR));
            if (how != H_DETACH) {
                at_ = KW_I2C_AT_TX;
                at_count = 0;
                CHECK(PUTS("\x02") == 1 && ((GET(1) == 1 && r_[0] == 0xFF) || how == H_ERROR));
                CHECK(saw(how == H_ACK || how == H_NACK ? "SLPRTZ" : "SLPRTE") && st(KW_I2C_FAIL_REFUSED) == 0u);
                CHECK(st(KW_I2C_FAIL_ABORT) == (how == H_TIME || how == H_ERROR));
            }
            done_with();
        }
    }
    /* the reads of a unit without a SUB: held where it claims them
     * SUB가 없는 유닛의 읽기는 유닛이 맡겠다고 한 시점에 클록을 잡는다. */
    how = H_ACK;
    serve(&raw_unit, 4);
    act = hold_at;
    at_ = KW_I2C_AT_SUB;
    at_count = 0;
    bench_on_hold = thread;
    CHECK(GET(1) == 1 && saw("SRTZ"));
    /* a controller that cannot hold
     * 클록을 잡을 수 없는 컨트롤러 */
    DATA->bus.tcaps &= (uint8_t)~KW_I2C_TCAP_HOLD;
    at_ = KW_I2C_AT_SUB;
    at_count = 0;
    CHECK(GET(1) == 0 && saw("SE") && st(KW_I2C_FAIL_REFUSED) == 1u);
    at_ = KW_I2C_AT_TX;
    at_count = 0;
    CHECK(GET(1) == 1 && r_[0] == 0xFF && saw("SRTZ"));
    done_with();
}

/* What a thread does with the frame that it holds.
 * 스레드가 보유한 프레임으로 하는 일 */
static int page_hold(struct kw_i2c_frame *f, uint32_t ev)
{
    if (ev == KW_I2C_AT_PARA && f->sub == 4u)
        kw_i2c_frame_recv(f, pool, 4);
    if (ev == KW_I2C_AT_PARA && f->sub == 3u)
        return f->p == 1u ? KW_I2C_T_HOLD : KW_I2C_T_ACK;
    return (ev == KW_I2C_AT_DATA && f->sub == 4u) || ev == KW_I2C_AT_READ ? KW_I2C_T_HOLD : KW_I2C_T_ACK;
}
static int thread_kind;
static void frame_thread(void)
{
    static uint8_t late[4];
    uint32_t t = kw_i2c_port_held(&P);
    struct kw_i2c_frame *f = &P.f;

    if (thread_kind == 1) {                                         /* too late: the wishes must not reach another frame
         * 너무 늦었다. 요청이 다른 프레임에 전달되면 안 된다. */
        bench_pass_ms(KW_CFG_I2C_TARGET_HOLD_MS + 5);
        kw_i2c_frame_recv(f, late, 4);
        kw_i2c_frame_set(f, 3, 3);
        CHECK(kw_i2c_frame_reply(&P, t, KW_I2C_T_ACK) == KW_ENOENT);
        thread_kind = 2;
        return;
    }
    if (f->ph != 0u && f->sub == 3u) {                              /* PARA grows to 2 bytes, then DATA of 1
         * PARA가 2바이트로 늘고 DATA 1바이트가 이어진다. */
        kw_i2c_frame_set(f, 2, 1);
    } else if (f->rd == 0u) {
        CHECK(f->got % 4u == 0u);
        kw_i2c_frame_recv(f, pool + f->got, 4);
    } else {
        memcpy(kw_i2c_frame_room(f), "\xC1\xC2", 2);
        kw_i2c_frame_send(f, kw_i2c_frame_room(f), 2);
    }
    CHECK(kw_i2c_frame_reply(&P, t, KW_I2C_T_ACK) == KW_OK);
}

static void test_threads(void)
{
    uint8_t b[12] = "\x04\x11";
    int i;

    serve(&point_unit, 12);
    act = page_hold;
    bench_on_hold = frame_thread;
    for (i = 0; i < 10; i++)
        b[2 + i] = (uint8_t)(0x31 + i);
    thread_kind = 0;
    CHECK(bench_put(OUR, b, 12, 1) == 12 && memcmp(pool, b + 2, 10) == 0 && got_ == 10 && saw("SLPDDZ"));
    CHECK(PUT("\x03\x05\x06\x07") == 4 && saw("SLPPDZ") && got_ == 1);
    CHECK(PUTS("\x02") == 1 && GET(3) == 3 && IS("\xC1\xC2\xFF") && saw("SLPRTZ"));
    thread_kind = 1;
    CHECK(bench_put(OUR, b, 12, 1) == 5 && st(KW_I2C_FAIL_ABORT) == 1u && saw("SLPDE") && thread_kind == 2);
    memset(pool, 0, sizeof pool);
    CHECK(bench_put(OUR, b, 12, 1) == 12 && memcmp(pool, b + 2, 10) == 0 && saw("SLPDDZ"));
    /* the wishes of one who is late before the next hold are gone as well
     * 다음 클록 유지 전에 늦게 온 쪽의 요청도 사라진다. */
    kw_i2c_frame_send(&P.f, b, 1);
    CHECK(bench_put(OUR, b, 12, 1) == 12 && memcmp(pool, b + 2, 10) == 0 && saw("SLPDDZ"));
    done_with();
}

/* ---- a unit goes -----------------------------------------------------------------------------------------------------
 * 유닛 해제 */
static void test_detach(void)
{
    int i, n;

    /* in the middle of a write into its memory, behind each byte: the memory is not touched again
     * 유닛 메모리에 쓰는 도중 각 바이트 뒤에서 해제한다. 이후 그 메모리에 다시 접근하지 않는다. */
    for (i = 0; i <= 8; i++) {
        serve(&point_unit, 12);
        act = pages;
        chunk = 3;
        memset(pool, 0, sizeof pool);
        CHECK(bench_start(OUR, 0) == 1);
        for (n = 0; n < i; n++)
            CHECK(bench_write(n == 0 ? 0x04 : (uint32_t)n) == 1);
        forget();
        CHECK(kw_i2c_port_detach(&P, &U) == KW_OK && kw_i2c_port_detach(&P, &U) == KW_ENOENT);
        memset(pool, 0xDD, sizeof pool);
        CHECK(bench_write(0x04) == 0 && bench_write(0x55) == 0);
        bench_stop_condition();
        for (n = 0; n < 8; n++)
            CHECK(pool[n] == 0xDD);
        CHECK(saw("") && st(KW_I2C_FAIL_UNKNOWN) == (i == 0));
        done_with();
    }
    /* in the middle of a read, and while a frame waits for its repeated START
     * 읽기 도중과 프레임이 반복 START를 기다리는 중 */
    serve(&point_unit, 12);
    act = pieces;
    per = 4;
    CHECK(PUTS("\x02") == 1 && bench_start(OUR, 1) == 1 && bench_read(1) == 0x70 && kw_i2c_port_detach(&P, &U) == KW_OK);
    memset(piece, 0, sizeof piece);
    forget();
    CHECK(bench_read(1) != 0x00 && bench_read(0) == 0xFF);
    bench_stop_condition();
    CHECK(saw("") && kw_i2c_port_attach(&P, &U, &point_unit, NULL, 0) == KW_OK && PUTS("\x02") == 1);
    forget();
    CHECK(kw_i2c_port_detach(&P, &U) == KW_OK && GET(1) == 0 && saw("") && st(KW_I2C_FAIL_UNKNOWN) == 1u);
    done_with();
    /* another unit than that of the frame
     * 해당 프레임의 유닛과 다른 유닛 */
    serve(&point_unit, 12);
    CHECK(kw_i2c_port_attach(&P, &U2, &raw_unit, NULL, 1) == KW_OK);
    act = only_reads;
    CHECK(PUTS("\x03\x11\x21") == 3 && kw_i2c_port_detach(&P, &U2) == KW_OK && bench_write(0x22) == 1 && bench_write(0x23) == 1 &&
          bench_write(0x24) == 1);
    bench_stop_condition();
    CHECK(saw("SSLPDZ"));
    done_with();

#if KW_CFG_MODULES
    /* unload: everything that lies in the module or refers to it, and nothing else
     * 모듈을 내릴 때는 모듈 안에 있거나 모듈을 참조하는 항목만 모두 제거한다. */
    {
        static uint8_t module[8];
        static struct kw_i2c_cmd c = { .sub = 0x70, .flags = KW_I2C_C_RW, .data = 1 };
        static struct kw_i2c_unit u = { .cmds = &c, .n = 1, .sub_len = 1 };
        uintptr_t lo = (uintptr_t)module, hi = lo + sizeof module;

        serve(&point_unit, 12);
        CHECK(kw_i2c_map_purge(lo, hi) == 0u);
        for (i = 0; i < 3; i++) {
            c.mem = i == 0 ? module : NULL;
            c.obj = i == 1 ? module + 7 : NULL;
            CHECK(kw_i2c_port_attach(&P, &U2, &u, i == 2 ? module : NULL, 0) == KW_OK);
            CHECK(kw_i2c_map_purge(hi, hi + 1u) == 0u && kw_dev_cb_purge(lo, hi) == 1u && kw_i2c_port_detach(&P, &U2) == KW_ENOENT);
        }
        CHECK(kw_i2c_port_attach(&P, &U2, &u, NULL, 0) == KW_OK && kw_i2c_map_purge((uintptr_t)&u, (uintptr_t)&u + 1u) == 1u);
        act = NULL;
        CHECK(PUT("\x00") == 1 && kw_i2c_map_purge((uintptr_t)room, (uintptr_t)room + 1u) == 1u && BUS->state->refs == 0u);
        CHECK(kw_i2c_port_unbind(&P) == KW_ENOENT && kw_i2c_map_purge(0u, UINTPTR_MAX) == 0u);
    }
#endif
}

/* ---- ready-made functions --------------------------------------------------------------------------------------------
 * 미리 제공하는 함수 */
static kw_sem_t sem;
static kw_evt_t evt;
static kw_work_t work;
static kw_msgq_t msgq = { .item = offsetof(struct kw_i2c_rec, data) + 5u }, small = { .item = offsetof(struct kw_i2c_rec, data) };
#define DO(s, fl, point, function, object, x) \
    { .sub = (s), .flags = KW_I2C_C_W | (fl), .data = 1, .mem = &var[0], .at = (point), .fn = (function), .obj = (object), .aux = (x) }
static const struct kw_i2c_cmd ready[] = {
    DO(0x00, 0, KW_I2C_AT_DATA, kw_i2c_do_sem, &sem, 0),
    DO(0x01, 0, KW_I2C_AT_DATA, kw_i2c_do_evt, &evt, 0x24),
    DO(0x02, 0, KW_I2C_AT_STOP, kw_i2c_do_work, &work, 0),
    DO(0x03, KW_I2C_C_HOLD, KW_I2C_AT_DATA, kw_i2c_do_sem, &sem, 0),
    DO(0x04, KW_I2C_C_HOLD, KW_I2C_AT_STOP, kw_i2c_do_sem, &sem, 0),
    DO(0x05, 0, KW_I2C_AT_DATA, kw_i2c_do_msgq, &small, 0),
    { .sub = 0x10, .span = 1, .flags = KW_I2C_C_W, .len = 1, .para = 2, .data = 4, .at = KW_I2C_AT_STOP, .fn = kw_i2c_do_msgq, .obj = &msgq },
    { .sub = 0x20, .flags = KW_I2C_C_RW | KW_I2C_C_HOLD, .para = 1, .data = 2, .at = KW_I2C_AT_DATA | KW_I2C_AT_READ,
      .fn = kw_i2c_do_msgq, .obj = &msgq },
};
static const struct kw_i2c_unit ready_unit = { .cmds = ready, .n = 8, .sub_len = 1 };
static int answered;
static void queue_thread(void)
{
    CHECK(q_n == 1 && q.rec.port == &P && q.rec.token == kw_i2c_port_held(&P) && q.rec.token != 0u);
    q_n = 0;
    if (q.rec.ev == KW_I2C_AT_READ)
        kw_i2c_frame_send(&P.f, "\x51\x52", 2);
    answered++;
    CHECK(kw_i2c_frame_reply(&P, q.rec.token, KW_I2C_T_ACK) == KW_OK);
}
static void sem_thread(void)
{
    CHECK(sems == 1);
    answered++;
    CHECK(kw_i2c_frame_reply(&P, kw_i2c_port_held(&P), KW_I2C_T_ACK) == KW_OK);
}

static void test_ready_made(void)
{
    serve(&ready_unit, 12);
    CHECK(PUT("\x00\x01") == 2 && sems == 1 && PUT("\x01\x01") == 2 && bits == 0x24u && events_ == 1);
    CHECK(PUT("\x02\x01") == 2 && works_ == 1);
    sems = 0;
    bench_on_hold = sem_thread;
    CHECK(PUT("\x03\x09") == 2 && answered == 1 && var[0] == 9 && PUT("\x04\x01") == 2 && sems == 2);
    CHECK(PUT("\x05\x01") == 1 && st(KW_I2C_FAIL_REFUSED) == 1u);                       /* no room in an item
         * 항목에 공간이 없다. */
    CHECK(PUT("\x11\x03\xA1\xA2\x01\x02\x03") == 7 && q_n == 1 && q.rec.port == &P && q.rec.sub == 0x11u && q.rec.len == 5u);
    CHECK(q.rec.token == 0u && q.rec.ev == KW_I2C_AT_STOP && memcmp(q_data(), "\xA1\xA2\x01\x02\x03", 5) == 0);
    CHECK(PUT("\x11\x03\xA1\xA2\x01\x02\x03") == 7 && st(KW_I2C_FAIL_REFUSED) == 1u);   /* the queue is full: counted
         * 큐가 가득 차서 횟수를 센다. */
    CHECK(PUT("\x20\x01\x02\x03") == 3 && st(KW_I2C_FAIL_REFUSED) == 1u);               /* and here the byte is refused
         * 여기서는 바이트를 거부한다. */
    q_n = 0;
    CHECK(PUT("\x10\x04\xA1\xA2\x01\x02\x03\x04") == 8 && q_n == 0 && st(KW_I2C_FAIL_REFUSED) == 1u);          /* too long
         * 너무 길다 */
    bench_on_hold = queue_thread;
    CHECK(PUT("\x20\x07\x02\x03") == 4 && answered == 2 && q.rec.len == 3u && memcmp(q_data(), "\x07\x02\x03", 3) == 0);
    CHECK(PUTS("\x20\x08") == 2 && GET(2) == 2 && IS("\x51\x52") && answered == 3 && q.rec.len == 1u && q_data()[0] == 8);
    done_with();

    kw_i2c_val_set(items, "\x0A\x0B", 2);
    kw_i2c_val_get(r_, items, 2);
    CHECK(IS("\x0A\x0B"));
}

/* ---- the end of a frame that only the bus knows ----------------------------------------------------------------------
 * 버스만 끝을 아는 프레임 */
static uint32_t sr_, p_, d_;
static int ends(struct kw_i2c_frame *f, uint32_t ev)
{
    if (ev == KW_I2C_AT_READ)
        kw_i2c_frame_set(f, 0, f->d);                               /* PARA is fixed in a read / 읽기에서 PARA는 고정이다. */
    sr_ = f->sr;
    p_ = f->p;
    d_ = f->d;
    return f->idx == 1u && ev == KW_I2C_AT_PARA ? KW_I2C_T_HOLD : KW_I2C_T_ACK;
}
static void long_wish(void)                                         /* a thread asks for more than 16 bits of DATA
     * 스레드가 16비트로 표현할 수 있는 길이보다 긴 DATA를 요청한다. */
{
    kw_i2c_frame_set(&P.f, 0, 70001);
    kw_i2c_frame_recv(&P.f, pool, 8);
    CHECK(kw_i2c_frame_reply(&P, kw_i2c_port_held(&P), KW_I2C_T_ACK) == KW_OK);
}

static void test_ends(void)
{
    static const struct kw_i2c_cmd c[] = {
        { .sub = 1, .flags = KW_I2C_C_RW | KW_I2C_C_PVAR | KW_I2C_C_VAR, .para = 2, .data = 2, .at = ALL & ~KW_I2C_AT_BYTE, .fn = note },
        { .sub = 7, .span = 1, .flags = KW_I2C_C_W | KW_I2C_C_VAR, .at = KW_I2C_AT_PARA | KW_I2C_AT_STOP, .fn = note },
    };
    static const struct kw_i2c_unit u = { .cmds = c, .n = 2, .sub_len = 1 };

    serve(&u, 12);
    act = ends;
    CHECK(PUT("\x01") == 1 && saw("SLZ") && p_ == 0u && sr_ == 0u);
    CHECK(PUT("\x01\x05") == 2 && saw("SLZ") && p_ == 1u);
    CHECK(PUT("\x01\x05\x06") == 3 && saw("SLPZ") && p_ == 2u);
    CHECK(PUTS("\x01\x05") == 2 && GET(1) == 1 && saw("SLRTZ") && p_ == 1u && sr_ == 0u);
    CHECK(PUTS("\x01\x05\x06\x07") == 4 && bench_start(OUR, 1) == 1 && saw("SLPZRT") && sr_ == 1u && p_ == 0u);
    bench_stop_condition();
    CHECK(saw("Z") && sr_ == 0u && GET(1) == 1 && saw("RTZ"));      /* the same command, alone / 같은 명령을 단독으로 보낸다. */
    CHECK(PUTS("\x01\x05\x06\x07") == 4 && bench_start(OUR + 1u, 0) == 0 && saw("SLPZ") && sr_ == 1u);
    bench_stop_condition();
    CHECK(PUTS("\x01\x05") == 2);                                   /* a bus error is no end / 버스 오류는 끝으로 보지 않는다. */
    bench_error();
    CHECK(saw("SLE") && st(KW_I2C_FAIL_ABORT) == 1u);
    bench_on_hold = long_wish;
    CHECK(PUT("\x08\x01\x02") == 3 && saw("PZ") && d_ == 70001u);
    CHECK(PUT("\x07") == 1 && saw("PZ"));
    done_with();
}

int main(void)
{
    test_rules();
    test_checks();
    test_points();
    test_ends();
    test_parts();
    test_restart();
    test_units();
    test_refused_units();
    test_holds();
    test_threads();
    test_detach();
    test_ready_made();
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
