/* Host test of the sub-addresses for I2C targets (kw/drivers/i2c_map.h), with the driver xi2c and the model of its controller.
 * First what every flag, hook and call is for; then random exchanges against a reference that takes the same bytes one at a
 * time, without rooms and phases, and says what is acknowledged, stored, sent, counted and called. */
#include <stdlib.h>
#include <kw/drivers/i2c_map.h>
#include <kw/kw_work.h>
#include "target_bench.h"

#define OUR 0x48u

/* ---- the kernel calls of the ready-made actions, as a record ------------------------------------------------- */
static union { struct kw_i2c_rec rec; uint8_t room[64]; } q;       /* the one message of the queue */
static int q_full, q_n;                     /* q_full: refuse the next one */
static int sems, works_, events_, jobs;
static const kw_msgq_t *job_queue;          /* its messages are counted in jobs */
static uint32_t bits;
kw_workq_t kw_sys_workq;

int kw_msgq_send(kw_msgq_t *mq, const void *item, uint32_t timeout)
{
    CHECK(timeout == KW_NO_WAIT);
    if (q_full || q_n)
        return KW_EAGAIN;
    memcpy(&q, item, mq->item);
    q_n = 1;
    jobs += mq == job_queue;
    return KW_OK;
}
int kw_sem_give(kw_sem_t *s) { (void)s; sems++; return KW_OK; }
int kw_evt_set(kw_evt_t *e, uint32_t b) { (void)e; bits |= b; events_++; return KW_OK; }
int kw_work_submit(kw_workq_t *wq, kw_work_t *w) { CHECK(wq == &kw_sys_workq && w != NULL); works_++; return 1; }
static const uint8_t *q_data(void) { return (const uint8_t *)&q + offsetof(struct kw_i2c_rec, data); }

/* ---- directed cases ---------------------------------------------------------------------------------------------- */
static struct kw_i2c_port P;
static uint8_t stage[20];

static uint32_t st(uint32_t why)            /* how often, since the last call */
{
    uint32_t n = P.stat[why];

    P.stat[why] = 0;
    return n;
}

static void done_with(void)                 /* nothing was counted that no case has asked for; the port goes */
{
    uint32_t i;

    for (i = 0; i < KW_I2C_FAIL_N; i++)
        CHECK(P.stat[i] == 0u);
    CHECK(kw_i2c_map_unbind(&P) == KW_OK && BUS->state->refs == 0u && DATA->bus.irq_lock.locked == 0u && P.map->d->map == NULL);
    CHECK(kw_i2c_map_unbind(&P) == KW_ENOENT && kw_sim_violations == 0u);
}

static struct { uint8_t op; uint32_t sub; uint16_t len; uint8_t data[8]; } acts[8];
static int nacts, act_answer;
static uint8_t act_len;                     /* READ: length that the action gives; 0: leaves it */
static int note(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    CHECK(DATA->bus.irq_lock.locked == 1u && nacts < 8 && a->port == &P && a->sub - l->sub <= l->span);
    acts[nacts].op = a->op;
    acts[nacts].sub = a->sub;
    acts[nacts].len = a->len;
    if (a->data != NULL)
        memcpy(acts[nacts].data, a->data, a->len < 8u ? a->len : 8u);
    nacts++;
    if (a->op == KW_I2C_OP_READ && act_len != 0u) {
        memset(a->data, 0x50 + act_len, act_len);
        a->len = act_len;
    }
    return act_answer;
}
static int acted(int n, uint32_t op, uint32_t sub, uint32_t len)        /* the last of n calls was this one */
{
    int same = nacts == n && (n == 0 || (acts[n - 1].op == op && acts[n - 1].sub == sub && acts[n - 1].len == len));

    if (!same)
        printf("%d actions, last: op %u sub 0x%x len %u\n", nacts, (unsigned)acts[nacts > 0 ? nacts - 1 : 0].op,
               (unsigned)acts[nacts > 0 ? nacts - 1 : 0].sub, (unsigned)acts[nacts > 0 ? nacts - 1 : 0].len);
    nacts = 0;
    return same;
}

static void fresh(const struct kw_i2c_map *m, uint32_t room)
{
    bench_reset(0, 0);
    nacts = act_answer = act_len = 0;
    q_full = q_n = 0;
    CHECK(kw_i2c_map_bind(&P, m, BUS, OUR, room != 0u ? stage : NULL, room) == KW_OK);
}
static int put(const void *b, int n) { return bench_put(OUR, b, n, 1); }
static int get(uint32_t sub, uint8_t *b, int n)     /* sub-address, repeated START, read */
{
    uint8_t s = (uint8_t)sub;

    return bench_put(OUR, &s, 1, 0) == 1 ? bench_get(OUR, b, n) : (bench_stop_condition(), -1);
}

static uint8_t cells[8], pair[2][2], var[4], cnt[4], fin[2], one;
static const struct kw_i2c_line plain[] = {
    { .sub = 0x00, .span = 7, .len = 1, .flags = KW_I2C_L_RW, .mem = cells, .fn = note },
    { .sub = 0x10, .span = 1, .len = 2, .flags = KW_I2C_L_RW, .mem = pair, .fn = note },
    { .sub = 0x20, .len = 4, .flags = KW_I2C_L_W | KW_I2C_L_VAR, .mem = var, .fn = note },
    { .sub = 0x21, .len = 4, .flags = KW_I2C_L_RW | KW_I2C_L_COUNT | KW_I2C_L_SENT, .mem = cnt, .fn = note },
    { .sub = 0x30, .flags = KW_I2C_L_W, .fn = note },
    { .sub = 0x31, .flags = KW_I2C_L_W | KW_I2C_L_NOW, .fn = note },
    { .sub = 0x40, .len = 2, .flags = KW_I2C_L_W | KW_I2C_L_AT_END, .mem = fin, .fn = note },
    { .sub = 0x50, .len = 1, .flags = KW_I2C_L_RW | KW_I2C_L_NOINC, .mem = &one, .fn = note },
    { .sub = 0x60, .len = 3, .flags = KW_I2C_L_R, .fn = note },
};
KW_I2C_MAP_DEFINE(plain_map, plain, 1, 0);

static void test_lines(void)
{
    uint8_t b[8];

    memset(cells, 0, sizeof cells);
    fresh(&plain_map, 5);
    CHECK(put("\x02\xA2\xA3\xA4", 4) == 4 && cells[2] == 0xA2 && cells[4] == 0xA4 && acted(1, KW_I2C_OP_WRITE, 2, 3));
    CHECK(bench_get(OUR, b, 2) == 2 && b[0] == 0 && P.sub == 7u && acted(0, 0, 0, 0));      /* from where the write has ended */
    CHECK(get(3, b, 2) == 2 && b[0] == 0xA3 && b[1] == 0xA4 && P.sub == 5u && nacts == 0);

    /* values of 2 bytes: never half of one, and one behind the other */
    CHECK(put("\x10\x01\x02\x03", 4) == 4 && pair[0][0] == 1 && pair[0][1] == 2 && pair[1][0] == 0);
    CHECK(acted(1, KW_I2C_OP_WRITE, 0x10, 2) && st(KW_I2C_FAIL_LENGTH) == 1u);
    CHECK(put("\x10\x01\x02\x03\x04", 5) == 5 && pair[1][1] == 4 && acted(2, KW_I2C_OP_WRITE, 0x11, 2));
    CHECK(get(0x10, b, 4) == 4 && b[0] == 1 && b[3] == 4 && P.sub == 0x12u && acted(2, KW_I2C_OP_READ, 0x11, 2));
    CHECK(get(0x10, b, 3) == 3 && P.sub == 0x11u && acted(2, KW_I2C_OP_READ, 0x11, 2));     /* the second only in part */

    /* 1 to 4 bytes; count byte; what was sent */
    CHECK(put("\x20\x07\x08", 3) == 3 && var[1] == 8 && acted(1, KW_I2C_OP_WRITE, 0x20, 2));
    CHECK(put("\x21\x03\x01\x02\x03", 5) == 5 && cnt[2] == 3 && acted(1, KW_I2C_OP_WRITE, 0x21, 3));
    CHECK(put("\x21\x00", 2) == 2 && acted(1, KW_I2C_OP_WRITE, 0x21, 0));
    CHECK(put("\x21\x05\x01", 3) == 1 && st(KW_I2C_FAIL_LENGTH) == 1u);                     /* count above len */
    CHECK(put("\x21\x03\x01", 3) == 3 && st(KW_I2C_FAIL_LENGTH) == 1u && acted(0, 0, 0, 0));    /* less than it says */
    act_len = 2;
    CHECK(get(0x21, b, 3) == 3 && b[0] == 2 && b[1] == 0x52 && acted(2, KW_I2C_OP_SENT, 0x21, 3));
    act_len = 0;

    /* commands: at STOP or at once; not by a sub-address that only sets the pointer; not with data */
    CHECK(put("\x30", 1) == 1 && acted(1, KW_I2C_OP_CMD, 0x30, 0));
    CHECK(put("\x30\x01", 2) == 1 && acted(0, 0, 0, 0) && st(KW_I2C_FAIL_LENGTH) == 1u);
    CHECK(get(0x30, b, 1) == 0 && acted(0, 0, 0, 0) && st(KW_I2C_FAIL_ACCESS) == 1u);
    CHECK(bench_start(OUR, 0) && bench_write(0x31) == 1 && acted(1, KW_I2C_OP_CMD, 0x31, 0));   /* before STOP */
    bench_stop_condition();
    CHECK(acted(0, 0, 0, 0));
    act_answer = KW_EPERM;
    CHECK(put("\x31", 1) == 0 && acted(1, KW_I2C_OP_CMD, 0x31, 0) && st(KW_I2C_FAIL_REFUSED) == 1u);
    act_answer = KW_OK;

    /* at the end, and only a frame of the right length */
    CHECK(bench_start(OUR, 0) && bench_write(0x40) && bench_write(1) && bench_write(2) && fin[0] == 0 && nacts == 0);
    bench_stop_condition();
    CHECK(fin[0] == 1 && fin[1] == 2 && acted(1, KW_I2C_OP_WRITE, 0x40, 2));
    CHECK(put("\x40\x07\x07\x07", 4) == 3 && fin[0] == 1 && acted(0, 0, 0, 0) && st(KW_I2C_FAIL_LENGTH) == 1u);
    CHECK(bench_put(OUR, "\x40\x07\x07", 3, 0) == 3);
    bench_error();
    CHECK(fin[0] == 1 && nacts == 0 && st(KW_I2C_FAIL_ABORT) == 1u);

    /* a cell that takes a stream */
    CHECK(put("\x50\x01\x02\x03", 4) == 4 && one == 3 && acted(3, KW_I2C_OP_WRITE, 0x50, 1) && P.sub == 0x50u);
    CHECK(get(0x50, b, 2) == 2 && b[0] == 3 && b[1] == 3);
    nacts = 0;

    /* made in the handler; more than fits is refused */
    act_len = 3;
    CHECK(get(0x60, b, 3) == 3 && b[2] == 0x53);
    act_len = 4;
    CHECK(get(0x60, b, 3) == 0 && st(KW_I2C_FAIL_REFUSED) == 1u);
    act_len = 0;
    act_answer = KW_EIO;
    CHECK(get(0x60, b, 1) == 0 && st(KW_I2C_FAIL_REFUSED) == 1u);
    act_answer = nacts = 0;

    /* unknown, read-only, nothing but the address, a write that ends in no line */
    CHECK(put("\x7F\x01", 2) == 0 && st(KW_I2C_FAIL_UNKNOWN) == 1u && get(0x7F, b, 1) == -1 && st(KW_I2C_FAIL_UNKNOWN) == 1u);
    CHECK(put("\x60\x01", 2) == 1 && st(KW_I2C_FAIL_ACCESS) == 1u && get(0x20, b, 1) == 0 && st(KW_I2C_FAIL_ACCESS) == 1u);
    CHECK(put("", 0) == 0 && put("\x07\x01\x02", 3) == 2 && cells[7] == 1 && st(KW_I2C_FAIL_UNKNOWN) == 1u);
    CHECK(get(0x07, b, 2) == 2 && b[0] == 1 && b[1] == 0xFF);
    done_with();
}

/* ---- the hooks -------------------------------------------------------------------------------------------------------- */
static uint32_t failed_why;
static void on_fail(struct kw_i2c_port *p, uint32_t why) { CHECK(p == &P); failed_why = why + 1u; }

static uint16_t reg16[2];
static const struct kw_i2c_line checked[] = {
    { .sub = 0x01, .len = 2, .flags = KW_I2C_L_RW, .mem = reg16, .fn = note },
    { .sub = 0x02, .len = 4, .flags = KW_I2C_L_RW | KW_I2C_L_COUNT, .mem = cnt },
    { .sub = 0x03, .flags = KW_I2C_L_W | KW_I2C_L_COUNT, .fn = note },
    { .sub = 0x04, .flags = KW_I2C_L_W | KW_I2C_L_NOW | KW_I2C_L_NOCHK, .fn = note },
    { .sub = 0x05, .flags = KW_I2C_L_W, .fn = note },
};
KW_I2C_MAP_DEFINE(sum_map, checked, 1, KW_I2C_MAP_NOINC, .check = kw_i2c_check_sum8, .chk_len = 1, .fail = on_fail);
KW_I2C_MAP_DEFINE(pec_map, checked, 1, KW_I2C_MAP_NOINC, .check = kw_i2c_check_pec, .chk_len = 1);

/* The packet error code, bit by bit. */
static uint8_t pec(const uint8_t *b, int n)
{
    uint32_t c = 0;
    int i, k;

    for (i = 0; i < n; i++)
        for (c ^= b[i], k = 0; k < 8; k++)
            c = (c & 0x80u) ? (c << 1 ^ 0x107u) : c << 1;
    return (uint8_t)c;
}

static void test_checks(void)
{
    uint8_t b[8], f[8];

    fresh(&sum_map, 6);
    CHECK(put("\x01\x10\x20\xCF", 4) == 4 && ((uint8_t *)reg16)[1] == 0x20 && acted(1, KW_I2C_OP_WRITE, 1, 2));
    CHECK(put("\x01\x11\x20\xCF", 4) == 3 && ((uint8_t *)reg16)[0] == 0x10 && st(KW_I2C_FAIL_CHECK) == 1u &&
          failed_why == KW_I2C_FAIL_CHECK + 1u && acted(0, 0, 0, 0));
    CHECK(get(1, b, 3) == 3 && (uint8_t)(1 + b[0] + b[1] + b[2]) == 0u);
    nacts = 0;
    CHECK(put("\x02\x02\x0A\x0B\xE7", 5) == 5 && cnt[1] == 0x0B);
    CHECK(put("\x03\x00\xFD", 3) == 3 && acted(1, KW_I2C_OP_WRITE, 3, 0));          /* a frame without data */
    CHECK(put("\x03\x00\xFE", 3) == 2 && st(KW_I2C_FAIL_CHECK) == 1u);
    CHECK(put("\x04", 1) == 1 && acted(1, KW_I2C_OP_CMD, 4, 0));
    CHECK(put("\x01\x10\x20", 3) == 3 && st(KW_I2C_FAIL_LENGTH) == 1u);             /* without its check byte */
    CHECK(put("\x05\xFB", 2) == 2 && acted(1, KW_I2C_OP_CMD, 5, 0));               /* a command with one */
    CHECK(put("\x05\xFC", 2) == 1 && st(KW_I2C_FAIL_CHECK) == 1u && acted(0, 0, 0, 0));
    CHECK(put("\x05", 1) == 1 && st(KW_I2C_FAIL_LENGTH) == 1u && acted(0, 0, 0, 0));    /* it does not act, and says so */
    done_with();

    fresh(&pec_map, 6);
    f[0] = OUR << 1; f[1] = 1; f[2] = 0x34; f[3] = 0x12;
    f[4] = pec(f, 4);
    CHECK(pec((const uint8_t *)"123456789", 9) == 0xF4);                            /* the check value of this CRC */
    CHECK(put(f + 1, 4) == 4 && ((uint8_t *)reg16)[0] == 0x34 && acted(1, KW_I2C_OP_WRITE, 1, 2));
    f[4] ^= 1u;
    CHECK(put(f + 1, 4) == 3 && st(KW_I2C_FAIL_CHECK) == 1u);
    CHECK(get(1, b, 3) == 3);
    f[2] = OUR << 1 | 1u; f[3] = b[0]; f[4] = b[1];
    CHECK(b[2] == pec(f, 5) && b[0] == 0x34);
    nacts = 0;
    done_with();
}

static const struct kw_i2c_line numbered[] = {
    { .sub = 0, .span = 7, .len = 1, .flags = KW_I2C_L_RW, .mem = cells, .fn = note },
};
/* A sub-address of 6 bytes: 'K' 'W' and a big-endian number, of which the last byte counts through the line. */
static const struct kw_i2c_line *six(struct kw_i2c_port *p, const uint8_t *key)
{
    if (key[0] != 'K' || key[1] != 'W' || key[2] != 0u || key[3] != 0u || key[4] != 9u || key[5] > numbered[0].span)
        return NULL;
    p->sub = key[5];
    return &numbered[0];
}
KW_I2C_MAP_DEFINE(six_map, numbered, 6, 0, .find = six);

static const struct kw_i2c_line wide[] = {
    { .sub = 0x000102, .span = 1, .len = 1, .flags = KW_I2C_L_RW, .mem = cells },
    { .sub = 0x030000, .len = 1, .flags = KW_I2C_L_RW, .mem = &one },
};
KW_I2C_MAP_DEFINE(be_map, wide, 3, 0);
KW_I2C_MAP_DEFINE(le_map, wide, 2, KW_I2C_MAP_SUB_LE);
static const struct kw_i2c_line bare[] = { { .sub = 0, .len = 4, .flags = KW_I2C_L_RW | KW_I2C_L_VAR, .mem = var, .fn = note } };
KW_I2C_MAP_DEFINE(bare_map, bare, 0, 0);
/* The address alone is the command (SMBus: quick command): at STOP, or before the address is acknowledged. */
static const struct kw_i2c_line quick[] = { { .sub = 0, .flags = KW_I2C_L_W, .fn = note } };
static const struct kw_i2c_line quick_now[] = { { .sub = 0, .flags = KW_I2C_L_W | KW_I2C_L_NOW, .fn = note } };
KW_I2C_MAP_DEFINE(quick_map, quick, 0, 0);
KW_I2C_MAP_DEFINE(quick_now_map, quick_now, 0, 0);

static void test_sub_addresses(void)
{
    uint8_t b[4];

    fresh(&be_map, 0);
    CHECK(put("\x00\x01\x03\x77", 4) == 4 && cells[1] == 0x77 && put("\x03\x00\x00\x66", 4) == 4 && one == 0x66);
    CHECK(put("\x00\x01\x04", 3) == 2 && st(KW_I2C_FAIL_UNKNOWN) == 1u);
    CHECK(put("\x00\x01", 2) == 2 && st(KW_I2C_FAIL_LENGTH) == 1u);                 /* half a sub-address */
    done_with();
    fresh(&le_map, 0);
    CHECK(put("\x02\x01\x55", 3) == 3 && cells[0] == 0x55);
    done_with();
    fresh(&six_map, 0);
    CHECK(put("KW\0\0\x09\x02\x44\x45", 8) == 8 && cells[2] == 0x44 && cells[3] == 0x45 && acted(1, KW_I2C_OP_WRITE, 2, 2));
    CHECK(put("KW\0\0\x08\x02\x44", 7) == 5 && st(KW_I2C_FAIL_UNKNOWN) == 1u);
    CHECK(bench_put(OUR, "KW\0\0\x09\x07", 6, 0) == 6 && bench_get(OUR, b, 2) == 2 && b[0] == cells[7] && b[1] == 0xFF);
    done_with();
    fresh(&bare_map, 4);                            /* none at all: every exchange is the value */
    CHECK(put("\x01\x02", 2) == 2 && var[1] == 2 && acted(1, KW_I2C_OP_WRITE, 0, 2));
    CHECK(put("\x03", 1) == 1 && var[0] == 3 && bench_get(OUR, b, 2) == 2 && b[0] == 3 && b[1] == 2);
    nacts = 0;
    done_with();
    fresh(&quick_map, 0);
    CHECK(bench_start(OUR, 0) == 1 && nacts == 0);
    bench_stop_condition();
    CHECK(acted(1, KW_I2C_OP_CMD, 0, 0));
    CHECK(put("\x01", 1) == 0 && st(KW_I2C_FAIL_LENGTH) == 1u && acted(0, 0, 0, 0));
    done_with();
    fresh(&quick_now_map, 0);
    CHECK(bench_start(OUR, 0) == 1 && acted(1, KW_I2C_OP_CMD, 0, 0));
    bench_stop_condition();
    CHECK(acted(0, 0, 0, 0));
    act_answer = KW_EPERM;
    CHECK(bench_start(OUR, 0) == 0 && acted(1, KW_I2C_OP_CMD, 0, 0) && st(KW_I2C_FAIL_REFUSED) == 1u);
    bench_stop_condition();
    done_with();
}

/* ---- the ready-made actions ----------------------------------------------------------------------------------------------- */
static kw_sem_t sem;
static kw_evt_t evt;
static kw_work_t work;
static kw_msgq_t msgq = { .item = offsetof(struct kw_i2c_rec, data) + 3u }, small = { .item = sizeof(struct kw_i2c_rec) };
static const struct kw_i2c_line ready[] = {
    { .sub = 1, .len = 2, .flags = KW_I2C_L_RW, .mem = reg16, .fn = kw_i2c_act_sem, .obj = &sem },
    { .sub = 2, .flags = KW_I2C_L_W, .fn = kw_i2c_act_evt, .obj = &evt, .aux = 0x8001 },
    { .sub = 3, .flags = KW_I2C_L_W, .fn = kw_i2c_act_work, .obj = &work },
    { .sub = 4, .len = 3, .flags = KW_I2C_L_W | KW_I2C_L_VAR, .fn = kw_i2c_act_msgq, .obj = &msgq },
    { .sub = 5, .len = 9, .flags = KW_I2C_L_W | KW_I2C_L_VAR, .fn = kw_i2c_act_msgq, .obj = &small },
    { .sub = 6, .len = 2, .flags = KW_I2C_L_RW | KW_I2C_L_HOLD, .fn = kw_i2c_act_sem, .obj = &sem },
    { .sub = 7, .len = 4, .flags = KW_I2C_L_RW | KW_I2C_L_HOLD | KW_I2C_L_COUNT, .fn = kw_i2c_act_msgq, .obj = &small },
    { .sub = 8, .flags = KW_I2C_L_W, .fn = kw_i2c_act_notify, .obj = NULL, .aux = 1 },
    { .sub = 9, .flags = KW_I2C_L_W | KW_I2C_L_NOW | KW_I2C_L_HOLD, .fn = kw_i2c_act_sem, .obj = &sem },
    { .sub = 10, .span = 1, .len = 2, .flags = KW_I2C_L_W | KW_I2C_L_HOLD, .mem = pair, .fn = kw_i2c_act_sem, .obj = &sem },
    { .sub = 12, .len = 3, .flags = KW_I2C_L_W | KW_I2C_L_HOLD | KW_I2C_L_VAR, .fn = kw_i2c_act_msgq, .obj = &msgq },
};
KW_I2C_MAP_DEFINE(ready_map, ready, 1, 0);

static int reply_verdict;
static uint32_t stale;
static void answer(void)                        /* the thread */
{
    uint32_t token = kw_i2c_map_held(&P);

    CHECK(token != 0u && token != stale);
    CHECK(kw_i2c_map_reply(&P, stale, KW_OK, "zz", 2) == KW_ENOENT && kw_i2c_map_held(&P) == token);
    CHECK(kw_i2c_map_reply(&P, token, reply_verdict, "ab", 2) == KW_OK);
    CHECK(kw_i2c_map_held(&P) == 0u && kw_i2c_map_reply(&P, token, KW_OK, "zz", 2) == KW_ENOENT);
    stale = token;
    q_n = 0;
}
static void too_late(void)
{
    stale = kw_i2c_map_held(&P);
    bench_pass_ms(KW_CFG_I2C_TARGET_HOLD_MS + 3u);
    CHECK(kw_i2c_map_held(&P) == 0u && kw_i2c_map_reply(&P, stale, KW_OK, "zz", 2) == KW_ENOENT);
    q_n = 0;
}

/* A thread that answers every message, with the token that the message has. */
static uint32_t early;
static void answer_both(void)
{
    uint32_t token = kw_i2c_map_held(&P);

    CHECK(token != 0u && early != token && q.rec.token == token);
    CHECK(kw_i2c_map_reply(&P, early, KW_OK, "zz", 2) == KW_ENOENT && kw_i2c_map_held(&P) == token);
    CHECK(kw_i2c_map_reply(&P, token, KW_OK, "ab", 2) == KW_OK);
    q_n = 0;
}

static void test_actions(void)
{
    uint8_t b[4];

    fresh(&ready_map, 9);
    sems = events_ = works_ = 0;
    CHECK(put("\x01\x34\x12", 3) == 3 && sems == 1 && get(1, b, 2) == 2 && sems == 1 && b[0] == 0x34);
    CHECK(put("\x02", 1) == 1 && events_ == 1 && bits == 0x8001u && put("\x03", 1) == 1 && works_ == 1);
    CHECK(put("\x04\x0A\x0B", 3) == 3 && q_n == 1 && q.rec.port == &P && q.rec.sub == 4u && q.rec.op == KW_I2C_OP_WRITE);
    CHECK(q.rec.len == 2u && q_data()[0] == 0x0A && q_data()[1] == 0x0B);
    CHECK(put("\x04\x0A\x0B\x0C", 4) == 3 && st(KW_I2C_FAIL_REFUSED) == 1u);        /* the queue is full: NACK, counted */
    q_n = 0;
    CHECK(put("\x04\x0A\x0B\x0C", 4) == 4 && q.rec.len == 3u && q_data()[2] == 0x0C);
    q_n = 0;
    CHECK(put("\x05\x01\x02\x03\x04\x05\x06\x07\x08\x09", 10) == 9 && st(KW_I2C_FAIL_REFUSED) == 1u && q_n == 0);  /* too long */
    CHECK(put("\x08", 1) == 1 && st(KW_I2C_FAIL_REFUSED) == 1u);                    /* no such thread: at STOP, only counted */

    /* a thread makes the value of a read, or judges a write */
    bench_on_hold = answer;
    reply_verdict = KW_OK;
    CHECK(get(6, b, 2) == 2 && b[0] == 'a' && b[1] == 'b' && P.sub == 7u);
    CHECK(get(7, b, 3) == 3 && b[0] == 2 && b[1] == 'a' && b[2] == 'b');
    CHECK(put("\x06\x01\x02", 3) == 3 && put("\x09", 1) == 1);
    reply_verdict = KW_EPERM;
    CHECK(get(6, b, 2) == 0 && st(KW_I2C_FAIL_REFUSED) == 1u);
    CHECK(put("\x06\x01\x02\x03", 4) == 2 && st(KW_I2C_FAIL_REFUSED) == 1u && put("\x09", 1) == 0 && st(KW_I2C_FAIL_REFUSED) == 1u);
    /* a controller that goes on behind the refusal: nothing of it arrives */
    memset(pair, 0, sizeof pair);
    CHECK(bench_start(OUR, 0) && bench_write(10) && bench_write(1) && bench_write(2) == 0 && st(KW_I2C_FAIL_REFUSED) == 1u);
    CHECK(bench_write(3) == 0 && bench_write(4) == 0 && pair[1][0] == 0);
    bench_stop_condition();
    bench_on_hold = too_late;                       /* the answer comes when the next controller asks: it does not get it */
    CHECK(get(7, b, 1) == 0 && st(KW_I2C_FAIL_ABORT) == 1u);
    bench_on_hold = answer;
    reply_verdict = KW_OK;
    CHECK(get(7, b, 3) == 3 && b[1] == 'a' && q.rec.token == stale);
    bench_on_hold = bench_error;
    CHECK(put("\x06\x01\x02", 3) == 2 && st(KW_I2C_FAIL_ABORT) == 1u && kw_i2c_map_held(&P) == 0u);
    /* a value that is complete only at STOP has nobody who waits: its message cannot answer the next question */
    CHECK(put("\x0C\x01", 2) == 2 && q_n == 1 && q.rec.sub == 12u && q.rec.len == 1u && q.rec.token == 0u);
    early = q.rec.token;
    q_n = 0;
    bench_on_hold = answer_both;
    CHECK(get(7, b, 3) == 3 && b[1] == 'a' && b[2] == 'b');
    CHECK(put("\x04\x0A\x0B\x0C", 4) == 4 && q.rec.token == 0u);                   /* a line without KW_I2C_L_HOLD */
    q_n = 0;
    /* a controller that cannot hold */
    DATA->bus.tcaps &= (uint8_t)~KW_I2C_TCAP_HOLD;
    CHECK(get(6, b, 2) == 0 && kw_i2c_map_reply(&P, P.tok, KW_OK, "ab", 2) == KW_ENOENT);
    done_with();
}

/* ---- threads: lines that come and go, copies, bind, purge -------------------------------------------------------------------- */
static struct kw_i2c_dline extra;
static int gone_by;                             /* how the line or the port goes while the clock is held */
static void go_away(void)
{
    uint32_t token = kw_i2c_map_held(&P);
    uintptr_t at = (uintptr_t)&extra;

    CHECK(token != 0u);
    if (gone_by == 0)
        CHECK(kw_i2c_map_remove(&plain_map, &extra) == KW_OK);
    else if (gone_by == 1)
        CHECK(kw_i2c_map_unbind(&P) == KW_OK);
    else if (gone_by == 2)
        CHECK(kw_dev_cb_purge(at, at + sizeof extra) == 1u);
    else
        CHECK(kw_dev_cb_purge((uintptr_t)&P, (uintptr_t)&P + 1u) == 1u);
    CHECK(DATA->held == 0u && kw_i2c_map_held(&P) == 0u && kw_i2c_map_reply(&P, token, KW_OK, "ab", 2) == KW_ENOENT);
    q_n = 0;
}

static int filtered;
static int own_handler(void *arg, uint32_t event, struct kw_i2c_txn *x)     /* looks at everything, refuses one address */
{
    CHECK(arg == &filtered);
    filtered++;
    return event == KW_I2C_TEV_START && x->addr == 0x4B ? KW_I2C_T_NACK : kw_i2c_map_event(&P, event, x);
}

static void test_threads(void)
{
    const struct kw_i2c_line add = { .sub = 0x02, .span = 1, .len = 2, .flags = KW_I2C_L_R | KW_I2C_L_HOLD, .fn = kw_i2c_act_sem };
    struct kw_i2c_target as = { .fn = own_handler, .arg = &filtered, .addr = OUR, .mask = 3 };
    uint8_t b[4];
    uint32_t before;

    memset(cells, 0x11, sizeof cells);
    /* An added line wins over the table, at once for a port whose pointer stands there, and gives its place back. */
    fresh(&plain_map, 5);
    extra.line = (struct kw_i2c_line){ .sub = 0x02, .len = 1, .flags = KW_I2C_L_RW, .mem = &one };
    one = 0x99;
    CHECK(put("\x02", 1) == 1 && kw_i2c_map_add(&plain_map, &extra) == KW_OK);
    CHECK(kw_i2c_map_add(&plain_map, &extra) == KW_EBUSY && extra.next == NULL);
    CHECK(bench_get(OUR, b, 2) == 2 && b[0] == 0x99 && b[1] == 0x11);
    CHECK(put("\x01\x71\x72\x73", 4) == 4 && one == 0x72 && cells[1] == 0x71 && cells[2] == 0x11 && cells[3] == 0x73);
    nacts = 0;
    CHECK(put("\x02", 1) == 1 && kw_i2c_map_remove(&plain_map, &extra) == KW_OK &&
          kw_i2c_map_remove(&plain_map, &extra) == KW_ENOENT);
    CHECK(bench_get(OUR, b, 1) == 1 && b[0] == 0x11);
    /* a controller that asks again and again until the line is there: a refused address has no END */
    extra.line.sub = 0x90;
    CHECK(put("\x90", 1) == 0 && st(KW_I2C_FAIL_UNKNOWN) == 1u && bench_get(OUR, b, 1) == 0 && st(KW_I2C_FAIL_UNKNOWN) == 1u);
    CHECK(kw_i2c_map_add(&plain_map, &extra) == KW_OK && bench_get(OUR, b, 1) == 1 && b[0] == one);
    CHECK(kw_i2c_map_remove(&plain_map, &extra) == KW_OK);
    extra.line.sub = 0x02;
    /* removed in the middle of a write to it: the memory is not touched again */
    extra.line.span = 3;
    extra.line.mem = b;
    memset(b, 0, sizeof b);
    CHECK(kw_i2c_map_add(&plain_map, &extra) == KW_OK && bench_start(OUR, 0) && bench_write(2) && bench_write(5));
    CHECK(kw_i2c_map_remove(&plain_map, &extra) == KW_OK && bench_write(6) == 0 && b[0] == 5 && b[1] == 0);
    bench_stop_condition();
    /* too long for the stage of the port, or for its count byte */
    extra.line = (struct kw_i2c_line){ .sub = 0x02, .len = 6, .flags = KW_I2C_L_RW };
    CHECK(kw_i2c_map_add(&plain_map, &extra) == KW_OK && put("\x02\x01", 2) == 1 && st(KW_I2C_FAIL_UNKNOWN) == 1u);
    CHECK(get(2, b, 1) == 0 && st(KW_I2C_FAIL_UNKNOWN) == 1u && kw_i2c_map_remove(&plain_map, &extra) == KW_OK);
    extra.line = (struct kw_i2c_line){ .sub = 0x02, .len = 256, .flags = KW_I2C_L_RW | KW_I2C_L_COUNT };
    CHECK(kw_i2c_map_add(&plain_map, &extra) == KW_EINVAL && kw_i2c_map_remove(&plain_map, &extra) == KW_ENOENT);
    CHECK(P.sub == 2u);
    done_with();

    /* A line or a port goes while the clock is held for it: the clock comes free by this alone. */
    for (gone_by = 0; gone_by < 4; gone_by++) {
        fresh(&plain_map, 5);
        extra.line = add;
        CHECK(kw_i2c_map_add(&plain_map, &extra) == KW_OK);
        bench_on_hold = go_away;
        CHECK(bench_put(OUR, "\x02", 1, 0) == 1 && bench_get(OUR, b, 1) == 0);
        if (gone_by == 1 || gone_by == 3) {
            CHECK(BUS->state->refs == 0u && put("\x01", 1) == 0 && kw_i2c_map_remove(&plain_map, &extra) == KW_OK);
            CHECK(plain_map.d->map == NULL);
        } else {
            memset(P.stat, 0, sizeof P.stat);
            CHECK(get(2, b, 1) == 1 && b[0] == cells[2]);
            done_with();
        }
        CHECK(kw_sim_violations == 0u);
    }

    /* unload: everything that lies in the module or refers to it, and nothing else */
    fresh(&plain_map, 5);
    extra.line = add;
    extra.line.obj = &sem;
    CHECK(kw_i2c_map_add(&plain_map, &extra) == KW_OK);
    CHECK(kw_i2c_map_purge((uintptr_t)&sem - 8u, (uintptr_t)&sem) == 0u && kw_i2c_map_purge((uintptr_t)&sem, (uintptr_t)&sem + 1u) == 1u);
    CHECK(kw_i2c_map_add(&plain_map, &extra) == KW_OK);
    CHECK(kw_dev_cb_purge((uintptr_t)&plain_map, (uintptr_t)&plain_map + 1u) == 2u);        /* a map: its lines and ports */
    CHECK(plain_map.d->map == NULL && BUS->state->refs == 0u && put("\x01", 1) == 0);
    CHECK(kw_i2c_map_add(&plain_map, &extra) == KW_OK);                                     /* a map without a port */
    CHECK(kw_dev_cb_purge((uintptr_t)&extra, (uintptr_t)&extra + 1u) == 1u && plain_map.d->map == NULL);

    /* a handler of one's own in front of the map, with a group of addresses */
    bench_reset(0, 0);
    CHECK(kw_i2c_map_bind_target(&P, &plain_map, BUS, &as, stage, 5) == KW_OK);
    filtered = 0;
    CHECK(bench_put(0x4A, "\x01\x42", 2, 1) == 2 && cells[1] == 0x42 && filtered == 3);
    CHECK(bench_put(0x4B, "\x01\x43", 2, 1) == 0 && cells[1] == 0x42 && filtered == 4);
    nacts = 0;
    done_with();

    /* copies in one piece */
    before = DATA->bus.irq_lock.locked;
    kw_i2c_map_set(&plain_map, pair, "\x0A\x0B", 2);
    kw_i2c_map_get(&plain_map, b, pair, 2);
    CHECK(b[0] == 0x0A && b[1] == 0x0B && before == 0u && plain_map.d->lock.locked == 0u);

    /* what bind refuses */
    {
        static struct kw_i2c_line bad[2];
        static struct kw_i2c_map_data d;
        struct kw_i2c_map m = { .lines = bad, .n = 2, .sub_len = 1, .d = &d };
        static struct kw_i2c_port p2;

        bad[0] = (struct kw_i2c_line){ .sub = 4, .span = 2, .len = 1, .flags = KW_I2C_L_R, .mem = cells };
        bad[1] = (struct kw_i2c_line){ .sub = 6, .len = 1, .flags = KW_I2C_L_R, .mem = cells };
        CHECK(kw_i2c_map_bind(&P, &m, BUS, OUR, NULL, 0) == KW_EINVAL);             /* overlap */
        bad[1].sub = 4;
        CHECK(kw_i2c_map_bind(&P, &m, BUS, OUR, NULL, 0) == KW_EINVAL);             /* twice */
        bad[1].sub = 7;
        m.sub_len = KW_CFG_I2C_MAP_SUB_MAX + 1;
        CHECK(kw_i2c_map_bind(&P, &m, BUS, OUR, NULL, 0) == KW_EINVAL);
        m.sub_len = 5;                                                              /* needs a decoder */
        CHECK(kw_i2c_map_bind(&P, &m, BUS, OUR, NULL, 0) == KW_EINVAL);
        m.sub_len = 1;
        bad[1].len = 2;
        CHECK(kw_i2c_map_bind(&P, &m, BUS, OUR, stage, 1) == KW_EINVAL);            /* the stage is too small */
        CHECK(kw_i2c_map_bind(&P, &m, BUS, 0x148, stage, 2) == KW_EINVAL && d.ports == NULL && d.map == NULL);
        CHECK(kw_i2c_map_bind(&P, &m, BUS, OUR, stage, 2) == KW_OK);
        CHECK(kw_i2c_map_bind(&p2, &m, BUS, OUR, stage, 2) == KW_EBUSY && d.ports == &P);
        CHECK(kw_i2c_map_bind(&p2, &m, BUS, OUR + 1u, stage, 2) == KW_OK);          /* one map, two addresses */
        CHECK(kw_i2c_map_unbind(&P) == KW_OK && d.map == &m && kw_i2c_map_unbind(&p2) == KW_OK && d.map == NULL);
    }
}

/* ---- random exchanges against a reference ------------------------------------------------------------------------------------- */
struct mem { uint8_t id, ctrl, status[2], lim[16], buf[64], var[8], cnt[6], atend[2], dyn; };
static struct mem A, Ref;
static struct counts { int ctrl, cmd, now, var_len, var_calls, cnt_len, cnt_calls, sent, job, fail[KW_I2C_FAIL_N]; } CA, CR;
static kw_msgq_t askq = { .item = sizeof(struct kw_i2c_rec) }, jobq = { .item = offsetof(struct kw_i2c_rec, data) + 4u };

static int f_ctrl(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    (void)l;
    if (a->op == KW_I2C_OP_WRITE)
        CA.ctrl += a->len;
    return KW_OK;
}
static int f_cmd(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    (void)l;
    CHECK(a->op == KW_I2C_OP_CMD && a->len == 0u);
    CA.cmd++;
    return KW_OK;
}
static int f_now(const struct kw_i2c_line *l, struct kw_i2c_acc *a) { (void)l; CHECK(a->op == KW_I2C_OP_CMD); CA.now++; return KW_OK; }
static int f_var(const struct kw_i2c_line *l, struct kw_i2c_acc *a) { (void)l; CA.var_len += a->len; CA.var_calls++; return KW_OK; }
static int f_cnt(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    (void)l;
    if (a->op == KW_I2C_OP_WRITE) {
        CA.cnt_len += a->len;
        CA.cnt_calls++;
    } else if (a->op == KW_I2C_OP_SENT) {
        CA.sent += a->len;
    }
    return KW_OK;
}

static const struct kw_i2c_line lines[] = {
    { .sub = 0x00, .len = 1, .flags = KW_I2C_L_R, .mem = &A.id },
    { .sub = 0x01, .len = 1, .flags = KW_I2C_L_RW, .mem = &A.ctrl, .fn = f_ctrl },
    { .sub = 0x02, .len = 2, .flags = KW_I2C_L_R, .mem = A.status },
    { .sub = 0x10, .span = 3, .len = 4, .flags = KW_I2C_L_RW, .mem = A.lim, .fn = kw_i2c_act_sem },
    { .sub = 0x20, .span = 63, .len = 1, .flags = KW_I2C_L_RW, .mem = A.buf },
    { .sub = 0x60, .flags = KW_I2C_L_W, .fn = f_cmd },
    { .sub = 0x61, .flags = KW_I2C_L_W | KW_I2C_L_NOW, .fn = f_now },
    { .sub = 0x70, .len = 8, .flags = KW_I2C_L_W | KW_I2C_L_VAR, .mem = A.var, .fn = f_var },
    { .sub = 0x71, .len = 6, .flags = KW_I2C_L_RW | KW_I2C_L_COUNT | KW_I2C_L_SENT, .mem = A.cnt, .fn = f_cnt },
    { .sub = 0x72, .len = 4, .flags = KW_I2C_L_W, .fn = kw_i2c_act_msgq, .obj = &jobq },
    { .sub = 0x80, .len = 4, .flags = KW_I2C_L_R | KW_I2C_L_HOLD, .fn = kw_i2c_act_msgq, .obj = &askq },
    { .sub = 0x90, .len = 2, .flags = KW_I2C_L_W | KW_I2C_L_AT_END, .mem = A.atend },
};
KW_I2C_MAP_DEFINE(map, lines, 1, 0);
static struct kw_i2c_dline dyn = { .line = { .sub = 0x01, .len = 1, .flags = KW_I2C_L_RW, .mem = &A.dyn } };
static int dyn_on;
static uint32_t rsub;                       /* the sub-address of the reference */
static int rsub_ok;                         /* it is known */

static const struct kw_i2c_line *ref_line(uint32_t sub)
{
    uint32_t i;

    if (dyn_on && sub == 0x01u)
        return &dyn.line;
    for (i = 0; i < sizeof lines / sizeof lines[0]; i++)
        if (sub - lines[i].sub <= lines[i].span)
            return &lines[i];
    return NULL;
}
static uint8_t *ref_mem(const struct kw_i2c_line *l) { return (uint8_t *)&Ref + ((uint8_t *)l->mem - (uint8_t *)&A); }
static int ref_plain(const struct kw_i2c_line *l)
{
    return l->len == 1u && l->mem != NULL;
}

/* What each byte of a write is answered with, and its effects. status: how the exchange ends. full: the job queue is. */
static void ref_write(const uint8_t *b, int n, int *ack, int status, int full)
{
    const struct kw_i2c_line *l;
    int i = 1, k, have, refuse = 0, pend = 0;

    for (k = 0; k < n; k++)
        ack[k] = 1;
    if (status < 0)
        CR.fail[KW_I2C_FAIL_ABORT]++;
    if (n == 0)
        return;
    rsub = b[0];
    rsub_ok = 1;
    l = ref_line(rsub);
    if (l == NULL) {
        CR.fail[KW_I2C_FAIL_UNKNOWN]++;
        i = 0;
        refuse = 1;
    } else if (l->len == 0u && (l->flags & KW_I2C_L_NOW)) {
        CR.now++;
    } else if (l->len == 0u && n == 1 && status == KW_I2C_END_STOP) {
        CR.cmd++;
    }
    while (i < n && !refuse) {
        l = ref_line(rsub);
        if (pend || l == NULL || !(l->flags & KW_I2C_L_W) || l->len == 0u) {
            CR.fail[pend || (l != NULL && (l->flags & KW_I2C_L_W)) ? KW_I2C_FAIL_LENGTH :
                    l == NULL ? KW_I2C_FAIL_UNKNOWN : KW_I2C_FAIL_ACCESS]++;
            refuse = 1;
        } else if (ref_plain(l)) {
            ref_mem(l)[rsub - l->sub] = b[i++];
            CR.ctrl += l->fn == f_ctrl;
            rsub++;
        } else if (l->flags & KW_I2C_L_COUNT) {
            have = b[i];
            if (have > (int)l->len) {
                CR.fail[KW_I2C_FAIL_LENGTH]++;
                refuse = 1;
            } else if (n - i - 1 < have) {          /* cut short: acknowledged, then dropped */
                CR.fail[KW_I2C_FAIL_LENGTH] += status >= 0;
                return;
            } else {
                memcpy(ref_mem(l), b + i + 1, (size_t)have);
                CR.cnt_len += have;
                CR.cnt_calls++;
                i += 1 + have;
                rsub++;
            }
        } else {
            have = n - i < (int)l->len ? n - i : (int)l->len;
            if (have < (int)l->len && !((l->flags & KW_I2C_L_VAR) && status >= 0)) {
                CR.fail[KW_I2C_FAIL_LENGTH] += status >= 0;
                return;
            }
            if (l->flags & KW_I2C_L_AT_END) {
                i += have;
                pend = 1;
                if (i == n && status >= 0) {        /* a longer frame is dropped whole */
                    memcpy(ref_mem(l), b + i - have, (size_t)have);
                    rsub++;
                }
                continue;
            }
            if (l->fn == kw_i2c_act_msgq && full) {
                CR.fail[KW_I2C_FAIL_REFUSED]++;
                i += have - 1;                      /* the last byte is refused */
                refuse = 1;
                break;
            }
            if (l->mem != NULL)
                memcpy(ref_mem(l) + (rsub - l->sub) * l->len, b + i, (size_t)have);
            if (l->fn == f_var) {
                CR.var_len += have;
                CR.var_calls++;
            }
            CR.job += l->fn == kw_i2c_act_msgq;
            i += have;
            rsub++;
        }
    }
    for (; i < n; i++)
        ack[i] = 0;
}

static uint8_t made(uint32_t sub, int i) { return (uint8_t)(sub * 3u + (uint32_t)i + 1u); }

/* The bytes of a read of n bytes; 0 if the address is refused. */
static int ref_read(uint8_t *out, int n, int status)
{
    const struct kw_i2c_line *l;
    int i = 0, k, len, first = 1;
    uint8_t block[8];

    while (i < n) {
        l = ref_line(rsub);
        if (l == NULL || !(l->flags & KW_I2C_L_R)) {
            if (first) {
                CR.fail[l == NULL ? KW_I2C_FAIL_UNKNOWN : KW_I2C_FAIL_ACCESS]++;
                return 0;
            }
            while (i < n)
                out[i++] = 0xFF;
            break;
        }
        first = 0;
        if (ref_plain(l)) {
            out[i++] = ref_mem(l)[rsub++ - l->sub];
            continue;
        }
        len = 0;
        if (l->flags & KW_I2C_L_COUNT)
            block[len++] = (uint8_t)l->len;
        for (k = 0; k < (int)l->len; k++)
            block[len++] = l->mem == NULL ? made(rsub, k) : ref_mem(l)[(rsub - l->sub) * l->len + (uint32_t)k];
        for (k = 0; k < len && i < n; k++)
            out[i++] = block[k];
        CR.sent += l->fn == f_cnt ? k : 0;
        if (k == len)
            rsub++;                                 /* only a value that went out whole */
    }
    if (status < 0)
        CR.fail[KW_I2C_FAIL_ABORT]++;
    return 1;
}

static void random_answer(void)                     /* the thread that makes the values of 0x80 */
{
    uint8_t d[4];
    int i;

    CHECK(q_n == 1 && q.rec.port == &P && q.rec.op == KW_I2C_OP_READ && q.rec.len == 4u);
    q_n = 0;
    for (i = 0; i < 4; i++)
        d[i] = made(q.rec.sub, i);
    CHECK(kw_i2c_map_reply(&P, q.rec.token, KW_OK, d, 4) == KW_OK);
}

static void compare(void)
{
    uint32_t i;
    int same = memcmp(&A, &Ref, sizeof A) == 0 && (!rsub_ok || P.sub == rsub);

    CA.job = jobs;
    for (i = 0; i < KW_I2C_FAIL_N; i++) {
        CA.fail[i] += P.stat[i];                    /* they stop at 65535, so they are taken away each time */
        P.stat[i] = 0;
    }
    if (!same || memcmp(&CA, &CR, sizeof CA) != 0)
        for (i = 0; i < sizeof CA / sizeof(int); i++)
            printf("%d/%d ", ((int *)&CA)[i], ((int *)&CR)[i]);
    CHECK(same && memcmp(&CA, &CR, sizeof CA) == 0);
}

static unsigned long n_writes, n_reads;

static void random_exchange(void)
{
    static const uint8_t subs[] = { 0x00, 0x01, 0x02, 0x03, 0x10, 0x11, 0x13, 0x14, 0x20, 0x21, 0x5C, 0x5F, 0x60, 0x61, 0x62, 0x70, 0x71,
                                    0x72, 0x80, 0x81, 0x90, 0xF0 };
    int ack[16], n, i, status, cut, read = rnd() % 3u == 0u;
    uint8_t b[16], out[16];

    if (rnd() % 64u == 0u) {                        /* a line comes or goes */
        CHECK((dyn_on ? kw_i2c_map_remove(&map, &dyn) : kw_i2c_map_add(&map, &dyn)) == KW_OK);
        dyn_on = !dyn_on;
    }
    if (rnd() % 8u == 0u) {                         /* a thread changes values */
        uint8_t v[3] = { (uint8_t)rnd(), (uint8_t)rnd(), (uint8_t)rnd() };

        kw_i2c_map_set(&map, A.status, v, 2);
        kw_i2c_map_set(&map, &A.id, v + 2, 1);
        memcpy(Ref.status, v, 2);
        Ref.id = v[2];
    }
    if (!read || !rsub_ok || rnd() % 2u) {          /* a write; before a read it sets the sub-address */
        n = read ? 1 : (int)(rnd() % 13u);
        b[0] = subs[rnd() % sizeof subs];
        for (i = 1; i < n; i++)
            b[i] = (uint8_t)rnd();
        if (n > 1 && b[0] == 0x71u && rnd() % 4u)
            b[1] = (uint8_t)(rnd() % 8u);
        status = read ? KW_I2C_END_RESTART : rnd() % 8u == 0u ? KW_EIO : rnd() % 4u == 0u ? KW_I2C_END_RESTART : KW_I2C_END_STOP;
        q_full = rnd() % 4u == 0u;
        ref_write(b, n, ack, status, q_full);
        CHECK(bench_start(OUR, 0) == 1);
        for (i = 0; i < n; i++)
            CHECK(bench_write(b[i]) == ack[i]);
        n_writes++;
        q_n = 0;
        q_full = 0;
        if (status == KW_EIO) {
            bench_error();
        } else if (status == KW_I2C_END_STOP) {
            bench_stop_condition();
        } else if (!read) {
            CHECK(bench_start(0x55u, 0) == 0);      /* a repeated START to somebody else */
            bench_stop_condition();
        }
        if (!read) {
            compare();
            return;
        }
    }
    n = 1 + (int)(rnd() % 11u);
    status = rnd() % 8u == 0u ? KW_EIO : KW_I2C_END_STOP;
    cut = rnd() % 4u == 0u;                         /* the controller stops behind a byte that it has acknowledged */
    if (!ref_read(out, n, status)) {
        CHECK(bench_start(OUR, 1) == 0);
        bench_stop_condition();
    } else {
        CHECK(bench_start(OUR, 1) == 1);
        for (i = 0; i < n; i++)
            CHECK(bench_read(i != n - 1 || cut) == out[i]);
        if (status == KW_EIO)
            bench_error();
        else
            bench_stop_condition();
    }
    n_reads++;
    q_n = 0;
    compare();
}

static void test_random(int rounds)
{
    int prefetch, i;

    for (prefetch = 0; prefetch < 2; prefetch++) {
        bench_reset(prefetch, 0);
        bench_on_hold = random_answer;
        jobs = q_n = q_full = 0;
        job_queue = &jobq;
        memset(&A, 0, sizeof A);
        memset(&CA, 0, sizeof CA);
        memset(&CR, 0, sizeof CR);
        A.id = 0xA5;
        Ref = A;
        rsub_ok = 0;
        CHECK(kw_i2c_map_bind(&P, &map, BUS, OUR, stage, 16) == KW_OK);
        for (i = 0; i < rounds; i++)
            random_exchange();
        CHECK(kw_i2c_map_unbind(&P) == KW_OK && kw_sim_violations == 0u && kw_irq_spurious == 0u);
    }
    printf("random: %lu writes, %lu reads; the last half refused or dropped: unknown %d, access %d, length %d, queue full %d, "
           "aborted %d\n", n_writes, n_reads, CR.fail[0], CR.fail[1], CR.fail[2], CR.fail[3], CR.fail[5]);
    CHECK(n_writes + n_reads >= 400000u);
}

int main(void)
{
    test_lines();
    test_checks();
    test_sub_addresses();
    test_actions();
    test_threads();
    test_random(200000);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
