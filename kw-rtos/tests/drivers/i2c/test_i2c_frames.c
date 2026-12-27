/* Random test of the frames for I2C targets (kw/drivers/i2c_map.h). Random units and commands: SUB of 0 to 4 bytes, LEN,
 * PARA and DATA from 0 on, rules and functions, points, rooms, holds. A random controller sends to them and reads;
 * behind every byte a reference, which takes the bytes one at a time and knows neither blocks nor phases, says what was
 * to be acknowledged, which calls were due in which order, what is stored, sent and counted. No byte may be lost,
 * doubled or out of place.
 * I2C 타깃의 프레임(kw/drivers/i2c_map.h)을 무작위로 시험한다. 유닛과 명령을 만들 때 SUB는 0~4바이트, LEN, PARA와 DATA는 0부터
 * 정한다. 규칙과 함수, 처리 시점, 공간, 클록 유지도 무작위로 정한다. 무작위 컨트롤러가 쓰고 읽으며 바이트마다 참조 구현으로
 * 대조한다. 참조 구현은 블록이나 단계를 모른 채 한 바이트씩 받아 무엇에 ACK를 보내야 했는지, 어떤 호출이 어떤 순서로
 * 필요했는지, 저장하고 보내고 센 내용이 무엇인지 판정한다. 어떠한 바이트도 누락, 중복되거나 위치가 어긋나면 안 된다. */
#include <stdlib.h>
#include <kw/drivers/i2c_map.h>
#include <kw/kw_work.h>
#include "target_bench.h"

#define OUR     0x48u
#define UNITS   5
#define CMDS    3
#define NOBODY  0x33u

/* The ready-made functions are not in this test.
 * 미리 제공되는 함수들은 이 테스트에 없다. */
kw_workq_t kw_sys_workq;
int kw_msgq_send(kw_msgq_t *mq, const void *item, uint32_t timeout) { (void)mq; (void)item; (void)timeout; return KW_EAGAIN; }
int kw_sem_give(kw_sem_t *s) { (void)s; return KW_OK; }
int kw_evt_set(kw_evt_t *e, uint32_t b) { (void)e; (void)b; return KW_OK; }
int kw_work_submit(kw_workq_t *wq, kw_work_t *w) { (void)wq; (void)w; return 1; }

/* ---- the device ------------------------------------------------------------------------------------------------------
 * 장치 */
struct kind {                               /* what the function of a command does; its bits, so that a failure can be printed
                                             * 실패 내용을 출력할 수 있도록 명령 함수의 동작을 비트로 기록한다. */
    uint8_t more_para, para_len, recv, send;    /* the last byte of PARA asks for 0 to 3 more; gives d; DATA into pool; answers
                                                 * PARA의 마지막 바이트가 0~3바이트를 더 요청한다. d를 지정하고 DATA를 pool에
                                                 * 넣으며 응답한다. */
    uint8_t rlen;                               /* bytes of the answer / 응답 바이트 수 */
    uint8_t passes;                             /* a unit without SUB that takes reads only / SUB 없이 읽기만 받는 유닛 */
};
static struct kw_i2c_port P;
static uint8_t room[64];
static struct kind       kinds[UNITS][CMDS];
static struct kw_i2c_cmd cmds[UNITS][CMDS];
static struct kw_i2c_unit units[UNITS];
static struct kw_i2c_use uses[UNITS];
static uint8_t mem[UNITS][CMDS][32], ref_mem[UNITS][CMDS][32];
static int order[UNITS], nunits;            /* the units that are attached, as they are asked
                                             * 요청받는 순서대로 나열한 연결된 유닛 */
static uint32_t cap;

static uint8_t pool[80], ans[32];           /* DATA of kw_i2c_frame_recv(); an answer / kw_i2c_frame_recv()의 DATA와 응답 */

/* Every call of the function, with its result and what a thread has made of a hold.
 * 각 함수 호출과 결과, 클록 유지 중 스레드가 처리한 내용을 기록한다. */
struct call { uint32_t ev; int r, verdict; uint32_t got, byte, chunk, why; };
enum { V_ACK, V_NACK, V_TIME, V_ERROR };
static struct call calls[32];
static int ncalls, taken;                   /* taken: those that the reference has seen / taken은 참조 구현이 확인한 항목이다. */
static struct kw_i2c_frame *held_frame;
static uint32_t held_token;

static uint8_t sent[128];                   /* the frame as it stood on the bus / 버스에 실린 그대로의 프레임 */
static int nsent;
static int bus_open;                        /* the next START is a repeated one / 다음 START는 반복 START다. */
static int starting;                        /* a new START is on the bus: a STOP that comes now is for the frame before
                                             * 새 START가 버스에 있다. 지금 오는 STOP은 앞 프레임용이다. */

/* What the function does at a point, itself or by a thread.
 * 해당 시점에 함수가 직접 또는 스레드를 통해 하는 일 */
static void act(struct kw_i2c_frame *f, uint32_t ev, struct call *c)
{
    const struct kind *k = f->cmd->obj;
    const uint8_t *para = kw_i2c_frame_para(f);
    uint32_t p = f->p, i;

    c->chunk = 1u + rnd() % 5u;
    switch (ev) {
    case KW_I2C_AT_LEN:                             /* its own meaning of LEN / 자체적으로 해석한 LEN의 의미 */
        kw_i2c_frame_set(f, p, f->len & 7u);
        break;
    case KW_I2C_AT_PARA:
        if (k->more_para && p == f->cmd->para && p != 0u && (para[p - 1u] & 3u)) {
            kw_i2c_frame_set(f, p + (para[p - 1u] & 3u), f->d);
            break;
        }
        if (k->para_len && p != 0u)
            kw_i2c_frame_set(f, p, para[p - 1u] >> 2 & 15u);
        if (k->recv)
            kw_i2c_frame_recv(f, pool, c->chunk);
        break;
    case KW_I2C_AT_DATA:
        if (k->recv && f->got < f->d)
            kw_i2c_frame_recv(f, pool + f->got, c->chunk);
        break;
    case KW_I2C_AT_READ:
    case KW_I2C_AT_TX:
        for (i = 0; i < sizeof ans; i++)
            ans[i] = (uint8_t)(f->sub * 3u + i * 5u + 1u);
        if (!k->send || f->got >= k->rlen)
            break;
        if (c->chunk > k->rlen - f->got)
            c->chunk = k->rlen - f->got;
        kw_i2c_frame_send(f, ans + f->got, c->chunk);
        break;
    default:
        break;
    }
}

static int open_para(const struct kw_i2c_frame *f);
static int early;                           /* the function has done its part before it held
                                             * 클록을 잡기 전에 함수가 맡은 일을 끝냈다. */
static int fn(struct kw_i2c_frame *f, uint32_t ev)
{
    const struct kind *k = f->cmd->obj;
    struct call *c = &calls[ncalls++];
    uint32_t dice = rnd() % 64u, head = 1u + f->s + f->l + f->p;

    CHECK(ncalls <= 32 && f->port == &P && f->arg == &units[(f->cmd - cmds[0]) / CMDS] && f->cmd->sub + f->idx == f->sub && f->n <= f->cap);
    /* every byte is where the bus had it; DATA that went to pool leaves no gap
     * 모든 바이트가 버스에 있던 위치와 같다. pool로 간 DATA도 빈틈을 남기지 않는다. */
    if (starting && ev == KW_I2C_AT_STOP)
        CHECK(f->n <= cap);
    else if (!k->recv || f->got == 0u || f->rd != 0u)
        CHECK(((int)f->n == nsent || (ev == KW_I2C_AT_ERR && (int)f->n < nsent)) && memcmp(f->b, sent, f->n) == 0);
    else if (!(f->b[0] & 1u))
        CHECK(f->n == head && memcmp(f->b, sent, head) == 0 && memcmp(pool, sent + head, f->got) == 0);
    if (ev == KW_I2C_AT_READ)
        CHECK(f->sr == bus_open && (f->rd == 0u || open_para(f)));
    if (ev == KW_I2C_AT_SUB)
        CHECK(f->sr == bus_open);
    *c = (struct call){ .ev = ev, .got = f->got, .byte = f->byte, .why = f->why };
    if (ev == KW_I2C_AT_SUB && k->passes && (!(f->b[0] & 1u) || (dice & 1u)))
        return c->r = KW_I2C_F_PASS;
    if (ev == KW_I2C_AT_ERR)
        return KW_I2C_T_ACK;
    if (dice == 0u)
        return c->r = KW_I2C_T_NACK;
    if (dice >= 8u || ev == KW_I2C_AT_STOP) {
        act(f, ev, c);
        return KW_I2C_T_ACK;
    }
    early = dice & 1u;
    if (early)
        act(f, ev, c);
    held_frame = f;
    held_token = f->token;
    return c->r = KW_I2C_T_HOLD;
}

static unsigned long n_frames, n_bytes, n_holds, n_late, n_detached;
static void thread(void)
{
    struct call *c;
    uint32_t dice = rnd() % 16u;
    int i = ncalls - 1;

    while (calls[i].r != KW_I2C_T_HOLD)
        i--;
    c = &calls[i];
    n_holds++;
    CHECK(held_frame == &P.f && kw_i2c_port_held(&P) == held_token);
    if (!early && dice != 14u)
        act(held_frame, c->ev, c);
    c->verdict = dice < 13u ? V_ACK : dice == 13u ? V_NACK : dice == 14u ? V_TIME : V_ERROR;
    if (c->verdict == V_ERROR) {
        bench_error();
    } else if (c->verdict == V_TIME) {
        bench_pass_ms(KW_CFG_I2C_TARGET_HOLD_MS + 5);
        n_late++;
        kw_i2c_frame_recv(held_frame, ans, 9);              /* must not reach the next frame / 다음 프레임에 전달되면 안 된다. */
        kw_i2c_frame_set(held_frame, 7, 7);
        CHECK(kw_i2c_frame_reply(&P, held_token, KW_I2C_T_ACK) == KW_ENOENT);
    } else {
        CHECK(kw_i2c_frame_reply(&P, held_token, c->verdict == V_ACK ? KW_I2C_T_ACK : KW_I2C_T_NACK) == KW_OK);
    }
}

/* ---- the reference ---------------------------------------------------------------------------------------------------
 * 참조 구현 */
static struct {
    const struct kw_i2c_cmd *c, *last;
    int u, last_u;                          /* unit / 유닛 */
    uint32_t sub, last_sub, len;
    uint32_t s, l, p, d, got, kept;         /* kept: bytes in the room of the port / kept는 포트 공간에 있는 바이트 수다. */
    uint32_t space;                         /* recv: room that is left / recv는 남은 공간이다. */
    int recv, len_in, para_in, data_in, dead, pend, read, held, broken;
    uint8_t data[80];
} R;
static uint32_t fails[KW_I2C_FAIL_N];
static unsigned long n_open;                /* PARA whose length only its end has told / 끝나야 길이를 알 수 있었던 PARA */
static int open_para(const struct kw_i2c_frame *f) { return f->p == R.p && f->rd == 1u + R.s + R.l + R.p; }

static const struct kind *kind_of(void) { return R.c->obj; }

static int ref_fail(uint32_t why)
{
    fails[why]++;
    if ((why == KW_I2C_FAIL_REFUSED || why == KW_I2C_FAIL_ABORT) && !R.read && R.c != NULL && R.kept == 1u + R.s && R.got == 0u)
        R.last = NULL;                                      /* its SUB was refused / 해당 SUB가 거부되었다. */
    R.dead = 1;
    R.pend = 0;
    if (R.c != NULL && (R.c->at & KW_I2C_AT_ERR)) {
        CHECK(taken < ncalls && calls[taken].ev == KW_I2C_AT_ERR && calls[taken].why == why);
        taken++;
    }
    return 0;
}

static void ref_act(uint32_t ev, const struct call *c)
{
    const struct kind *k = kind_of();
    const uint8_t *para = sent + 1 + R.s + R.l;

    if (ev == KW_I2C_AT_LEN) {
        R.d = R.len & 7u;
    } else if (ev == KW_I2C_AT_PARA) {
        if (k->more_para && R.p == R.c->para && R.p != 0u && (para[R.p - 1u] & 3u)) {
            R.p += para[R.p - 1u] & 3u;
            R.para_in = 0;
            return;
        }
        if (k->para_len && R.p != 0u)
            R.d = para[R.p - 1u] >> 2 & 15u;
        if (k->recv) {
            R.recv = 1;
            R.space = c->chunk;
        }
    } else if (ev == KW_I2C_AT_DATA && k->recv && R.got < R.d) {
        R.space = c->chunk;
    }
}

/* The call at this point, if the command asked for it. 1: go on; 0: the frame is refused.
 * 명령이 요청했다면 이 시점에 호출한다. 1이면 계속 진행하고 0이면 프레임을 거부한다. */
static int ref_point(uint32_t ev)
{
    const struct call *c = &calls[taken];

    if (!(R.c->at & ev))
        return 1;
    if (taken >= ncalls || c->ev != ev || (ev != KW_I2C_AT_TX && c->got != R.got))
        printf("due 0x%x got %u; call %d of %d: 0x%x got %u\n", (unsigned)ev, (unsigned)R.got, taken, ncalls, (unsigned)c->ev, (unsigned)c->got);
    CHECK(taken < ncalls && c->ev == ev && (ev == KW_I2C_AT_TX || c->got == R.got));
    CHECK(ev != KW_I2C_AT_BYTE || c->byte == sent[nsent - 1]);
    taken++;
    if (c->r == KW_I2C_T_HOLD) {
        if (R.held)
            return ref_fail(KW_I2C_FAIL_REFUSED);           /* twice at one byte / 한 바이트에서 두 번 */
        R.held = 1;
        if (c->verdict == V_TIME || c->verdict == V_ERROR) {
            R.broken = c->verdict == V_ERROR;
            return ref_fail(KW_I2C_FAIL_ABORT);
        }
        if (c->verdict == V_NACK)
            return ref_fail(KW_I2C_FAIL_REFUSED);
    } else if (c->r < 0) {
        return ref_fail(KW_I2C_FAIL_REFUSED);
    }
    ref_act(ev, c);
    return 1;
}

static uint32_t base_d(const struct kw_i2c_cmd *c, uint32_t sub)
{
    return ((c->flags & KW_I2C_C_RUN) ? c->span + 1u - (sub - c->sub) : c->data) + ((c->flags & KW_I2C_C_PEC) != 0);
}
static uint8_t *ref_item(void)
{
    uint32_t idx = R.sub - R.c->sub;

    return ref_mem[R.u][R.c - cmds[R.u]] + ((R.c->flags & KW_I2C_C_RUN) ? idx : idx * R.c->data);
}
static uint8_t crc(const uint8_t *b, uint32_t n, uint32_t c)
{
    uint32_t k;

    while (n-- != 0u)
        for (c ^= *b++, k = 0; k < 8u; k++)
            c = (c & 0x80u) ? (c << 1 ^ 0x107u) : c << 1;
    return (uint8_t)c;
}
static int pec_ok(void)
{
    return !(R.c->flags & KW_I2C_C_PEC) || R.got == 0u || (!R.recv && crc(sent, (uint32_t)nsent, 0) == 0u);
}
static void ref_store(void)
{
    uint32_t n = R.got - ((R.c->flags & KW_I2C_C_PEC) && R.got != 0u), i;
    uint32_t most = (R.c->flags & KW_I2C_C_RUN) ? R.c->span + 1u - (R.sub - R.c->sub) : R.c->data;

    if (R.c->mem != NULL && !R.recv)
        for (i = 0; i < n && i < most; i++)
            ref_item()[i] = R.data[i];
}

enum { NONE, MORE, MINE, REFUSED };
/* k bytes of SUB are in.
 * SUB를 k바이트 받았다. */
static int ref_claim(uint32_t k)
{
    int i, j, u, longer = 0;
    uint32_t sub = 0, n;

    for (i = 0; i < nunits; i++) {
        u = order[i];
        longer |= units[u].sub_len > k;
        if (units[u].sub_len != k)
            continue;
        for (n = 0, sub = 0; n < k; n++)
            sub |= (uint32_t)sent[1 + n] << 8 * ((units[u].flags & KW_I2C_U_SUB_LE) ? n : k - 1u - n);
        for (j = 0; j < CMDS; j++) {
            const struct kw_i2c_cmd *c = &cmds[u][j];

            if (k == 0u ? j != 0 : j >= (int)units[u].n || sub - c->sub > c->span)
                continue;
            R.c = c;
            R.u = u;
            R.sub = sub;
            R.s = k;
            R.l = c->len;
            R.p = c->para;
            R.d = base_d(c, sub);
            if ((c->at & KW_I2C_AT_SUB) && taken < ncalls && calls[taken].ev == KW_I2C_AT_SUB && calls[taken].r == KW_I2C_F_PASS) {
                taken++;
                R.c = NULL;
                continue;
            }
            if (!R.read) {
                R.last = c;
                R.last_u = u;
                R.last_sub = sub;
            }
            return ref_point(KW_I2C_AT_SUB) ? MINE : REFUSED;
        }
    }
    R.c = NULL;
    if (!longer && !R.read)
        R.last = NULL;
    return longer ? MORE : NONE;
}

/* Every point that the bytes make due. 1: acknowledged.
 * 수신한 바이트에 따라 처리할 모든 시점을 확인한다. 1이면 ACK를 보냈다. */
static int ref_due(void)
{
    const struct kw_i2c_cmd *c = R.c;
    uint32_t n = (uint32_t)nsent - 1u, pec = (c->flags & KW_I2C_C_PEC) != 0;

    for (;;) {
        if (!R.len_in) {
            if (n < R.s + R.l)
                return 1;
            R.len_in = 1;
            for (R.len = 0, n = 0; n < R.l; n++)
                R.len = R.len << 8 | sent[1 + R.s + n];
            n = (uint32_t)nsent - 1u;
            if (c->at & KW_I2C_AT_LEN) {
                if (!ref_point(KW_I2C_AT_LEN))
                    return 0;
            } else if (R.l != 0u) {
                uint32_t all = (c->flags & KW_I2C_C_LEN_ALL) ? R.p : 0u;

                if (R.len < all || R.len - all + pec > R.d)
                    return ref_fail(KW_I2C_FAIL_LENGTH);
                R.d = R.len - all + pec;
            }
        } else if (!R.para_in) {
            if (n < R.s + R.l + R.p)
                return 1;
            R.para_in = 1;
            if (!ref_point(KW_I2C_AT_PARA))
                return 0;
        } else if (!(c->flags & KW_I2C_C_W)) {
            return 1;
        } else if (R.got < R.d) {
            if (!R.recv || R.space != 0u)
                return 1;
            if (!ref_point(KW_I2C_AT_DATA))
                return 0;
            if (R.space == 0u)
                return ref_fail(KW_I2C_FAIL_LENGTH);
        } else if (R.data_in) {
            return 1;
        } else {
            R.data_in = 1;
            if (!pec_ok())
                return ref_fail(KW_I2C_FAIL_CHECK);
            if (!(c->flags & KW_I2C_C_AT_STOP))
                ref_store();
            if (!ref_point(KW_I2C_AT_DATA))
                return 0;
        }
    }
}

static int ref_byte(uint8_t x)              /* 1: to be acknowledged / 1이면 ACK를 보내야 한다. */
{
    int r, kept = 1;

    R.held = 0;
    if (R.dead)
        return 0;
    if (R.c != NULL && R.len_in && R.para_in) {
        if (!(R.c->flags & KW_I2C_C_W))
            return ref_fail(KW_I2C_FAIL_ACCESS);
        if (R.got >= R.d)
            return ref_fail(KW_I2C_FAIL_LENGTH);
        kept = !R.recv;
        if (kept && R.kept == cap)
            return ref_fail(KW_I2C_FAIL_LENGTH);
        R.space -= !kept;
        R.data[R.got++] = x;
    } else if (R.kept == cap) {
        return ref_fail(KW_I2C_FAIL_LENGTH);
    }
    R.kept += (uint32_t)kept;
    if (R.c == NULL) {
        r = ref_claim((uint32_t)nsent - 1u);
        if (r != MINE)
            return r == MORE ? 1 : r == NONE ? ref_fail(KW_I2C_FAIL_UNKNOWN) : 0;
    } else if (!ref_point(KW_I2C_AT_BYTE)) {
        return 0;
    }
    return ref_due();
}

static void ref_stop(void)
{
    R.pend = 0;
    R.dead = 1;
    if (R.c->at & KW_I2C_AT_STOP) {
        CHECK(taken < ncalls && calls[taken].ev == KW_I2C_AT_STOP && calls[taken].got == R.got);
        fails[KW_I2C_FAIL_REFUSED] += calls[taken].r < 0;
        taken++;
    }
}

static void ref_end(int status)
{
    uint32_t fl = R.c != NULL ? R.c->flags : 0u;

    R.held = 0;
    if (R.dead)
        return;
    if (status < 0) {
        (void)ref_fail(KW_I2C_FAIL_ABORT);
    } else if (R.read) {
        ref_stop();
    } else if (R.c == NULL) {
        R.dead = 1;
        if (nsent > 1)
            (void)ref_fail(KW_I2C_FAIL_LENGTH);
    } else if (!R.len_in || (!R.para_in && !(fl & KW_I2C_C_PVAR))) {
        (void)ref_fail(KW_I2C_FAIL_LENGTH);
    } else {
        int open = R.para_in && (fl & KW_I2C_C_W) && R.got < R.d, var = (fl & (KW_I2C_C_VAR | KW_I2C_C_RUN)) != 0;

        if (!R.para_in) {
            R.p = (uint32_t)nsent - 1u - R.s - R.l;
            n_open++;
        }
        if (open && (R.got != 0u ? !var : !(fl & KW_I2C_C_R) && (!var || (fl & KW_I2C_C_PEC)))) {
            (void)ref_fail(KW_I2C_FAIL_LENGTH);
        } else if (open && !pec_ok()) {
            (void)ref_fail(KW_I2C_FAIL_CHECK);
        } else if (status == KW_I2C_END_RESTART && R.got == 0u && (fl & KW_I2C_C_R)) {
            R.pend = 1;
            R.dead = 1;
        } else {
            if (open || (fl & KW_I2C_C_AT_STOP))
                ref_store();
            ref_stop();
        }
    }
}

static int ref_start(int read, int restart)
{
    const struct kw_i2c_cmd *c = R.c;
    int r;

    R.held = R.broken = 0;
    if (R.pend && !(read && restart))
        ref_stop();
    R.got = 0;
    R.read = read;
    R.dead = R.recv = 0;
    if (R.pend) {                                           /* the write part goes on / 쓰기 부분이 계속된다. */
        R.pend = 0;
        return R.kept++ < cap ? 1 : ref_fail(KW_I2C_FAIL_LENGTH);
    }
    R.c = NULL;
    R.len_in = R.para_in = R.data_in = 0;
    R.kept = 1;
    r = ref_claim(0);
    if (!read)
        return r == MINE ? ref_due() : r == MORE ? 1 : r == NONE ? ref_fail(KW_I2C_FAIL_UNKNOWN) : 0;
    if (r == REFUSED)
        return 0;
    if (r != MINE) {
        if (R.last == NULL)
            return ref_fail(KW_I2C_FAIL_UNKNOWN);
        c = R.last;
        R.c = c;
        R.u = R.last_u;
        R.sub = R.last_sub;
        R.d = base_d(c, R.sub);
    }
    R.s = R.l = R.p = 0;
    return 1;
}

/* DEV+R was seen: whether it is acknowledged, and the answer of the rule or the first piece.
 * DEV+R을 감지했다. ACK 여부와 규칙의 응답 또는 첫 조각을 확인한다. */
static uint8_t out[64];
static uint32_t avail, spent;               /* bytes of the answer; those that were sent / 응답의 바이트 수와 보낸 바이트 수 */
static int ref_read(void)
{
    uint32_t pec = (R.c->flags & KW_I2C_C_PEC) != 0, n, most, i, head = (R.c->flags & KW_I2C_C_RCOUNT) != 0;
    const struct kind *k = kind_of();

    avail = spent = 0;
    if (!(R.c->flags & KW_I2C_C_R))
        return ref_fail(KW_I2C_FAIL_ACCESS);
    if (!ref_point(KW_I2C_AT_READ))
        return 0;
    if (k->send && k->rlen != 0u && (R.c->at & KW_I2C_AT_READ)) {
        avail = calls[taken - 1].chunk;
        memcpy(out, ans, sizeof ans);
    } else if (R.c->mem != NULL) {
        most = (R.c->flags & KW_I2C_C_RUN) ? R.c->span + 1u - (R.sub - R.c->sub) : R.c->data;
        n = R.d > pec ? R.d - pec : 0u;
        n = n > most ? most : n;
        if (R.kept + head + n + pec > cap)
            return ref_fail(KW_I2C_FAIL_LENGTH);
        out[0] = (uint8_t)n;
        for (i = 0; i < n; i++)
            out[head + i] = ref_item()[i];
        avail = head + n;
        if (pec) {
            out[avail] = crc(out, avail, crc(sent, (uint32_t)nsent, 0));
            avail++;
        }
    }
    return 1;
}

static int muted;
static uint8_t ref_next(void)               /* the next byte that goes out / 다음에 나가는 바이트 */
{
    R.held = 0;
    if (!R.dead && spent == avail && !muted) {
        muted = 1;
        if (R.c->at & KW_I2C_AT_TX) {
            const struct call *c = &calls[taken];
            const struct kind *k = kind_of();

            CHECK(taken < ncalls && c->ev == KW_I2C_AT_TX && c->got == spent);
            if (c->r < 0 || (c->r == KW_I2C_T_HOLD && c->verdict == V_NACK)) {
                taken++;                                    /* no more, and no failure / 더는 없고 실패도 없다. */
            } else if (ref_point(KW_I2C_AT_TX) && k->send && spent < k->rlen) {
                memcpy(out, ans, sizeof ans);
                avail += c->chunk;
                muted = 0;
            }
        }
    }
    return R.dead || muted ? 0xFF : out[spent++];
}

/* ---- the controller --------------------------------------------------------------------------------------------------
 * 컨트롤러 */
static void compare(void)
{
    uint32_t i;
    int same = 1;

    CHECK(taken == ncalls);
    ncalls = taken = 0;
    for (i = 0; i < KW_I2C_FAIL_N; i++) {
        same &= P.stat[i] == fails[i];
        if (P.stat[i] != fails[i])
            printf("stat[%u] %u, not %u\n", (unsigned)i, P.stat[i], (unsigned)fails[i]);
    }
    if (!same || memcmp(mem, ref_mem, sizeof mem) != 0)
        printf("frame %lu: SUB 0x%x of unit %d, flags 0x%x, at 0x%x, %s, %d bytes%s%s\n", n_frames, (unsigned)R.sub, R.u,
               R.c != NULL ? R.c->flags : 0u, R.c != NULL ? R.c->at : 0u, R.read ? "read" : "write", nsent,
               R.broken ? ", broken off in a hold" : "", bus_open ? ", bus open" : "");
    CHECK(same && memcmp(mem, ref_mem, sizeof mem) == 0);
    CHECK(DATA->bus.irq_lock.locked == 0u && DATA->held == 0u);
}

static void end_frame(void)                 /* how it goes on / 다음 진행 방법 */
{
    uint32_t dice = rnd() % 16u;

    bus_open = 0;
    if (R.broken)
        return;
    if (dice == 0u) {
        bench_error();
        ref_end(KW_EIO);
    } else if (dice < 3u) {
        CHECK(bench_start(NOBODY, 0) == 0);
        ref_end(KW_I2C_END_RESTART);
        if (dice == 1u)
            bench_stop_condition();
        else
            bus_open = 1;
    } else {
        bench_stop_condition();
        ref_end(KW_I2C_END_STOP);
    }
}

static uint8_t next_byte(const struct kw_i2c_cmd *want, const struct kw_i2c_unit *t)
{
    uint32_t n = (uint32_t)nsent - 1u, i;

    if (R.c == NULL && t->sub_len != 0u) {                  /* towards the command that is meant / 의도한 명령을 향해 진행한다. */
        i = n < t->sub_len ? n : 0u;
        return (uint8_t)((want->sub + rnd() % (want->span + 1u)) >> 8 * ((t->flags & KW_I2C_U_SUB_LE) ? i : t->sub_len - 1u - i));
    }
    if (R.c != NULL && !R.len_in)
        return (uint8_t)(R.l == 2u && n == R.s ? 0u : rnd() % 12u);
    if (R.c != NULL && R.para_in && (R.c->flags & KW_I2C_C_PEC) && R.got + 1u >= R.d && rnd() % 8u)
        return crc(sent, (uint32_t)nsent, 0);
    return (uint8_t)rnd();
}

static void detach_some(int mid)
{
    int i = (int)(rnd() % (uint32_t)nunits), u = order[i];

    if (nunits < 2)
        return;
    if (mid && (R.c == NULL || R.dead))
        return;
    if (mid)
        for (i = 0; order[i] != R.u; i++)
            ;
    u = order[i];
    CHECK(kw_i2c_port_detach(&P, &uses[u]) == KW_OK);
    n_detached++;
    memset(&uses[u], 0xAA, sizeof uses[u]);
    if (R.c != NULL && R.u == u) {
        R.dead = 1;
        R.pend = 0;
    }
    if (R.last_u == u)
        R.last = NULL;
    memmove(order + i, order + i + 1, (size_t)(nunits - i - 1) * sizeof order[0]);
    if (rnd() % 2u) {                                       /* and comes back, behind the others or in front
                                                             * 다른 항목 뒤나 맨 앞에 다시 들어온다. */
        int first = (int)(rnd() % 2u);

        if (first)
            memmove(order + 1, order, (size_t)(nunits - 1) * sizeof order[0]);
        order[first ? 0 : nunits - 1] = u;
        CHECK(kw_i2c_port_attach(&P, &uses[u], &units[u], &units[u], first) == KW_OK);
    } else {
        nunits--;
    }
}

static void write_frame(void)
{
    int u = order[rnd() % (uint32_t)nunits], ack, a;
    const struct kw_i2c_cmd *want = &cmds[u][units[u].n != 0u ? rnd() % units[u].n : 0u];
    uint8_t x;

    n_frames++;
    memset(pool, 0xCC, sizeof pool);
    sent[0] = OUR << 1;
    nsent = 1;
    starting = 1;
    ack = bench_start(OUR, 0);
    starting = 0;
    a = ref_start(0, 0);
    CHECK((ack == a || R.broken) && taken == ncalls);
    ncalls = taken = 0;
    while (a && !R.broken && nsent < 60) {
        if (R.c != NULL && R.len_in && R.para_in && (R.got >= R.d || !(R.c->flags & KW_I2C_C_W) || (R.c->flags & KW_I2C_C_R))
            ? rnd() % 8u : rnd() % 48u == 0u)
            break;
        if (R.c != NULL && (R.c->flags & KW_I2C_C_PVAR) && R.len_in && !R.para_in && rnd() % 4u == 0u)
            break;
        if (R.dead && rnd() % 2u)
            break;
        if (rnd() % 256u == 0u)
            detach_some(1);
        x = next_byte(want, &units[u]);
        sent[nsent] = x;
        nsent++;
        ack = bench_write(x);
        n_bytes++;
        a = ref_byte(x);
        if (ack != a && !R.broken)
            printf("byte %d (0x%02x) acknowledged %d, not %d\n", nsent - 1, x, ack, a);
        CHECK(ack == a || R.broken);
        if (R.recv)
            CHECK(memcmp(pool, R.data, R.got) == 0);
        CHECK(taken == ncalls);
        ncalls = taken = 0;
    }
}

static void read_frame(int restart)
{
    int n = 1 + (int)(rnd() % 12u), i, ack, a, pend = R.pend && restart;
    uint8_t x, y;

    n_frames += !pend;
    if (!pend)
        nsent = 0;
    sent[nsent++] = OUR << 1 | 1u;
    muted = 0;
    starting = !pend;
    ack = bench_start(OUR, 1);
    starting = 0;
    a = ref_start(1, restart) && ref_read();
    CHECK(ack == a || R.broken || bench_broken);
    if (bench_broken && !R.broken) {                        /* in a piece that was fetched ahead / 미리 가져온 조각 안에 있다. */
        (void)ref_next();
        CHECK(R.broken);
    }
    for (i = 0; ack && !R.broken && i < n; i++) {
        if (rnd() % 256u == 0u) {
            detach_some(1);
            if (R.dead) {                                   /* the piece that was fetched ahead counts, too
                                                             * 미리 가져온 조각도 센다. */
                fails[KW_I2C_FAIL_ABORT] += taken < ncalls && calls[taken].r == KW_I2C_T_HOLD && calls[taken].verdict == V_TIME;
                taken = ncalls;
            }
        }
        x = (uint8_t)bench_read(i != n - 1);
        n_bytes++;
        if (R.dead)
            continue;                                       /* detached: no answer is promised but 0xFF at its end
                                                             * 연결을 해제한 뒤에는 끝에 오는 0xFF 외에 어떤 응답도 보장되지
                                                             * 않는다. */
        y = ref_next();
        if (bench_broken && !R.broken) {
            (void)ref_next();
            CHECK(R.broken);
        }
        if (x != y && !R.broken)
            printf("byte %d of a read is 0x%02x, not 0x%02x\n", i, x, y);
        CHECK(x == y || R.broken);
    }
    if (hw.prefetch && !R.dead && taken < ncalls && calls[taken].ev == KW_I2C_AT_TX) {
        const struct call *c = &calls[taken];               /* fetched ahead / 미리 가져왔다. */

        if (c->r < 0 || (c->r == KW_I2C_T_HOLD && c->verdict == V_NACK))
            taken++;
        else {
            R.held = 0;
            (void)ref_point(KW_I2C_AT_TX);
        }
    }
    R.got = spent;
}

static void new_device(void)
{
    const struct kw_i2c_target as = { .addr = OUR };
    int u, j, tight = rnd() % 4u == 0u, r;

    nunits = 1 + (int)(rnd() % UNITS);
    cap = tight ? 6u + rnd() % 20u : sizeof room;
    memset(&R, 0, sizeof R);
    R.dead = 1;
    memset(fails, 0, sizeof fails);
    memset(cmds, 0, sizeof cmds);
    CHECK(kw_i2c_port_bind(&P, BUS, &as, room, cap) == KW_OK);
    for (u = 0; u < nunits; u++) {
        uint32_t s = rnd() % 8u ? 1u + rnd() % 4u : 0u;

        units[u] = (struct kw_i2c_unit){ .sub_len = (uint8_t)s, .flags = (uint8_t)(rnd() % 4u ? 0u : KW_I2C_U_SUB_LE) };
        for (j = 0; j < (s != 0u ? CMDS : 1); j++) {
            struct kw_i2c_cmd *c = &cmds[u][j];
            struct kind *k = &kinds[u][j];

            /* the low byte tells the units apart; the others are 1 to 3, so a long SUB can begin like a short one
             * 하위 바이트로 유닛을 구분한다. 나머지는 1~3이므로 긴 SUB가 짧은 SUB와 똑같이 시작할 수 있다. */
            c->sub = s == 0u ? 0u : (uint32_t)(u << 5 | j << 3);
            if (s > 1u)
                c->sub |= 0x01020300u >> 8 * (4u - s) & ~0xFFu;
            c->span = s != 0u ? (uint16_t)(rnd() % 4u) : 0u;
            c->flags = (uint16_t)(1u + rnd() % 3u);                                     /* R, W or both / R, W 또는 둘 다 */
            c->flags |= (uint16_t)((rnd() % 4u ? 0u : KW_I2C_C_VAR) | (rnd() % 4u ? 0u : KW_I2C_C_AT_STOP) |
                                   (rnd() % 4u ? 0u : KW_I2C_C_PEC) | (rnd() % 4u ? 0u : KW_I2C_C_RCOUNT) |
                                   (rnd() % 5u ? 0u : KW_I2C_C_RUN) | (rnd() % 4u ? 0u : KW_I2C_C_PVAR));
            c->len = (uint8_t)(rnd() % 2u ? 0u : 1u + rnd() % 2u);
            c->para = (uint8_t)(rnd() % 4u);
            c->data = (uint16_t)(rnd() % 9u);
            c->mem = rnd() % 3u ? mem[u][j] : NULL;
            c->at = rnd() % 4u ? (uint16_t)(rnd() & 0x1FFu) : 0u;
            c->fn = fn;
            c->obj = k;
            *k = (struct kind){ .more_para = rnd() % 2u, .para_len = rnd() % 2u, .send = rnd() % 2u, .rlen = (uint8_t)(rnd() % 14u) };
            if (!(c->at & KW_I2C_AT_PARA))
                k->more_para = k->para_len = 0;
            k->recv = (c->at & KW_I2C_AT_PARA) && (c->at & KW_I2C_AT_DATA) && rnd() % 2u;
            if (!(c->at & KW_I2C_AT_LEN) && c->len != 0u && rnd() % 2u)
                c->flags |= KW_I2C_C_LEN_ALL;
            if (s == 0u) {
                k->passes = nunits > 1 && rnd() % 4u;
                c->at |= k->passes ? KW_I2C_AT_SUB : 0u;
            }
        }
        if (s != 0u) {
            units[u].cmds = cmds[u];
            units[u].n = (uint16_t)j;
        } else {
            units[u].any = cmds[u];
        }
    }
    for (u = 0; u < nunits; u++) {
        order[u] = u;
        r = kw_i2c_port_attach(&P, &uses[u], &units[u], &units[u], 0);
        if (r != KW_OK) {                                   /* the rules need more room than this port has
                                                             * 규칙에 필요한 공간이 이 포트보다 크다. */
            CHECK(r == KW_EINVAL && tight);
            for (j = 0; j < CMDS; j++)
                cmds[u][j].mem = NULL;
            CHECK(kw_i2c_port_attach(&P, &uses[u], &units[u], &units[u], 0) == KW_OK);
        }
    }
}

static void test_random(uint32_t devices, uint32_t frames)
{
    uint32_t i, k, prefetch, total[KW_I2C_FAIL_N] = { 0 };

    for (prefetch = 0; prefetch < 2u; prefetch++) {
        bench_reset((int)prefetch, 0);
        bench_on_hold = thread;
        for (i = 0; i < devices; i++) {
            new_device();
            for (k = 0; k < frames; k++) {
                if (rnd() % 6u != 0u) {
                    write_frame();
                    if (!R.broken && !R.dead && R.c != NULL && R.len_in &&
                        (R.para_in || (R.c->flags & KW_I2C_C_PVAR)) && (R.c->flags & KW_I2C_C_R) && R.got == 0u &&
                        rnd() % 4u) {
                        ref_end(KW_I2C_END_RESTART);
                        bus_open = 1;
                        read_frame(1);
                    }
                } else {
                    read_frame(bus_open);
                }
                end_frame();
                compare();
                if (rnd() % 64u == 0u)
                    detach_some(0);
            }
            CHECK(kw_i2c_port_unbind(&P) == KW_OK && kw_sim_violations == 0u && kw_irq_spurious == 0u);
            for (k = 0; k < KW_I2C_FAIL_N; k++)
                total[k] += fails[k];
        }
    }
    printf("random: %lu frames, %lu bytes, %u devices; %lu holds, %lu too late; %lu units detached; refused or dropped: unknown %u, "
           "access %u, length %u, refused %u, check %u, aborted %u\n", n_frames, n_bytes, (unsigned)(2u * devices), n_holds, n_late,
           n_detached, (unsigned)total[0], (unsigned)total[1], (unsigned)total[2], (unsigned)total[3], (unsigned)total[4],
           (unsigned)total[5]);
    CHECK(n_frames >= 100000u && n_open > 1000u);
    for (k = 0; k < KW_I2C_FAIL_N; k++)
        CHECK(total[k] > 500u);
}

int main(void)
{
    test_random(3000, 60);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
