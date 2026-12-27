/* Host test of the target role of class i2c: its events, blocks and holds, with the driver xi2c and the model of its controller.
 * First every case by itself; then a random controller that mixes START, repeated START, STOP, refusals, reads cut short, errors
 * of the bus and general calls, while holds are answered, run out, are cut or lose their registration.
 * xi2c 드라이버와 컨트롤러 모델을 사용해 i2c 클래스의 타깃 역할에서 이벤트, 블록, 클록 유지를 호스트 테스트한다. 먼저 각
 * 케이스를 따로 실행한다. 이어서 무작위 컨트롤러가 START, 반복 START, STOP, 거부, 중간에 끝난 읽기, 버스 오류와 일반 호출을
 * 섞어 보낸다. 그동안 클록 유지는 응답, 만료, 중단, 등록 해제로 끝난다. */
#include <stdlib.h>
#include "target_bench.h"

/* ---- directed cases: a target whose answers are set by the test ----------------------------------------------
 * 정해진 케이스에서는 테스트가 타깃의 응답을 지정한다. */
#define A1 0x30u
#define A2 0x31u

struct script {
    char log[96];                   /* W R (START), w (RX), r (TX), P S E T (END)
                                     * W R(START), w(RX), r(TX), P S E T(END)로 기록한다. */
    int start, rx, tx;              /* what the handler answers / 핸들러의 응답 */
    uint8_t room[8];                /* write: blocks of `block` bytes / 쓰기는 `block`바이트 단위 블록으로 처리한다. */
    uint16_t block;                 /* 0: the preset byte / 0이면 미리 설정한 바이트다. */
    uint8_t out[8];
    uint16_t out_len;               /* read: the block that is given at START, and the one of a TX event
                                     * 읽기에서는 START 때 주는 블록과 TX 이벤트 때 주는 블록 */
    uint8_t seen[32];
    uint16_t nseen, count, last;    /* bytes received; x->count, x->len of END / 받은 바이트 수와 END의 x->count, x->len */
    uint32_t token;
    uint8_t addr, flags;
};

static int scripted(void *arg, uint32_t event, struct kw_i2c_txn *x)
{
    struct script *s = arg;
    uint32_t n = (uint32_t)strlen(s->log);
    int r = KW_I2C_T_ACK;

    CHECK(x->bus == BUS && DATA->bus.irq_lock.locked == 1u);
    s->token = x->token;
    switch (event) {
    case KW_I2C_TEV_START:
        s->addr = x->addr;
        s->flags = x->flags;
        s->nseen = 0;
        if (x->flags & KW_I2C_TF_READ) {
            s->log[n] = 'R';
            CHECK(x->len == 0u);
            if (s->out_len != 0u && s->start == KW_I2C_T_ACK) {
                x->buf = s->out;
                x->len = s->out_len;
            }
        } else {
            s->log[n] = 'W';
            CHECK(x->len == 1u);
            if (s->block != 0u) {
                x->buf = s->room;
                x->len = s->block;
            }
        }
        r = s->start;
        break;
    case KW_I2C_TEV_RX:
        s->log[n] = 'w';
        CHECK(s->nseen + x->len <= sizeof s->seen);
        memcpy(s->seen + s->nseen, x->buf, x->len);
        s->nseen = (uint16_t)(s->nseen + x->len);
        CHECK(x->count == s->nseen);
        r = s->rx;
        break;
    case KW_I2C_TEV_TX:
        s->log[n] = 'r';
        x->buf = s->out;
        x->len = s->out_len;
        r = s->tx;
        break;
    default:
        s->log[n] = x->status == KW_I2C_END_STOP ? 'P' : x->status == KW_I2C_END_RESTART ? 'S' : x->status == KW_EIO ? 'E' :
                    x->status == KW_ETIMEOUT ? 'T' : '?';
        s->count = x->count;
        s->last = x->len;
        if (!(x->flags & KW_I2C_TF_READ) && s->nseen + x->len <= sizeof s->seen)
            memcpy(s->seen + s->nseen, x->buf, x->len);
        break;
    }
    s->log[n + 1u] = '\0';
    CHECK(n + 2u < sizeof s->log);
    return r;
}

static struct script S1, S2;
static struct kw_i2c_target T1, T2;

static void script_reset(void)
{
    static const uint8_t data[8] = { 0xD0, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7 };

    memset(&S1, 0, sizeof S1);
    memcpy(S1.out, data, sizeof data);
    S1.out_len = 1;
    S2 = S1;
}

/* A fresh system with targets at A1 and A2.
 * A1과 A2에 타깃이 있는 새 시스템 */
static void two_targets(void)
{
    bench_reset(0, 0);
    script_reset();
    T1 = (struct kw_i2c_target){ .fn = scripted, .arg = &S1, .addr = A1 };
    T2 = (struct kw_i2c_target){ .fn = scripted, .arg = &S2, .addr = A2, .hold_ms = 5 };
    CHECK(kw_i2c_target_register(BUS, &T1) == KW_OK && kw_i2c_target_register(BUS, &T2) == KW_OK);
}

static struct kw_i2c_tstat stats(void)
{
    struct kw_i2c_tstat s;

    CHECK(kw_i2c_target_get_stats(BUS, &s) == KW_OK);
    return s;
}

static void quiet(void)             /* nothing is left over: no hold, no timer, no reference too many, the bus works
                                     * 남은 클록 유지, 타이머, 불필요한 참조가 없고 버스가 동작한다. */
{
    static uint8_t b;

    CHECK(DATA->held == 0u && !kw_i2c_target_active(&DATA->bus) && DATA->bus.irq_lock.locked == 0u);
    CHECK(kw_i2c_write_read(BUS, ADDR, "\x10", 1, &b, 1) == KW_OK && b == 0xA0);
    CHECK(kw_sim_violations == 0u && kw_irq_spurious == 0u && clockless == 0u);
}

static void test_blocks(void)
{
    static const uint8_t b[7] = { 1, 2, 3, 4, 5, 6, 7 };
    uint8_t in[8];

    two_targets();
    S1.block = 3;                                   /* one event for three bytes; what is left comes with END
                                                     * 3바이트에 이벤트 하나가 오고 남은 것은 END와 함께 온다. */
    CHECK(bench_put(A1, b, 7, 1) == 7 && strcmp(S1.log, "WwwP") == 0);
    CHECK(S1.count == 7u && S1.last == 1u && memcmp(S1.seen, b, 7) == 0);
    script_reset();
    S1.block = 7;
    CHECK(bench_put(A1, b, 6, 1) == 6 && strcmp(S1.log, "WP") == 0 && S1.count == 6u && S1.last == 6u);
    CHECK(memcmp(S1.seen, b, 6) == 0);

    script_reset();                                 /* a read out of blocks of 4 / 4바이트 블록 단위의 읽기 */
    S1.out_len = 4;
    CHECK(bench_get(A1, in, 6) == 6 && strcmp(S1.log, "RrP") == 0 && S1.count == 6u && S1.last == 2u);
    CHECK(in[0] == 0xD0 && in[3] == 0xD3 && in[4] == 0xD0 && in[5] == 0xD1);
    script_reset();                                 /* 4 of 4 bytes, but the controller asks for a fifth: never sent
                                                     * 4바이트 중 4바이트를 다 보냈지만 컨트롤러가 다섯 번째를 요청한다. 실제로
                                                     * 보내지는 않는다. */
    S1.out_len = 4;
    CHECK(bench_start(A1, 1) && bench_read(1) == 0xD0 && bench_read(1) == 0xD1 && bench_read(1) == 0xD2 && bench_read(1) == 0xD3);
    bench_stop_condition();
    CHECK(strcmp(S1.log, "RrP") == 0 && S1.count == 4u && S1.last == 0u);
    CHECK(S2.log[0] == '\0' && stats().fill == 0u);
    quiet();
}

static void test_refusals(void)
{
    uint8_t in[3];

    two_targets();
    S1.start = KW_EBUSY;                            /* any negative value / 임의의 음수 */
    CHECK(bench_put(A1, "\1\2", 2, 1) == 0 && bench_get(A1, in, 3) == 0 && strcmp(S1.log, "WR") == 0);
    CHECK(stats().refused == 2u);
    script_reset();
    S1.rx = KW_I2C_T_NACK;                          /* a byte; the exchange goes on until its end
                                                     * 한 바이트다. 교환은 끝까지 계속된다. */
    CHECK(bench_put(A1, "\1\2", 2, 1) == 0 && strcmp(S1.log, "WwP") == 0 && S1.count == 1u);
    script_reset();
    S1.tx = KW_I2C_T_NACK;                          /* no more data: 0xFF, one event, exact count
                                                     * 데이터가 더 없으면 0xFF를 보내고 이벤트 한 번과 정확한 개수를 확인한다. */
    CHECK(bench_get(A1, in, 3) == 3 && in[0] == 0xD0 && in[1] == 0xFF && in[2] == 0xFF);
    CHECK(strcmp(S1.log, "RrP") == 0 && S1.count == 1u && stats().fill == 2u);
    script_reset();
    S1.out_len = 0;                                 /* an empty block is no data, too / 빈 블록도 데이터가 없는 경우다. */
    CHECK(bench_get(A1, in, 1) == 1 && in[0] == 0xFF && strcmp(S1.log, "RrP") == 0 && S1.count == 0u);
    quiet();

    /* A controller that acknowledges its address by itself: every byte is refused instead, and the handler sees nothing.
     * 주소에 스스로 ACK를 보내는 컨트롤러다. 대신 모든 바이트를 거부하고 핸들러에는 아무것도 보이지 않는다. */
    bench_reset(0, 1);
    script_reset();
    CHECK(kw_i2c_target_register(BUS, &T1) == KW_OK);
    S1.start = KW_I2C_T_NACK;
    CHECK(bench_put(A1, "\1\2", 2, 1) == 0 && strcmp(S1.log, "W") == 0);
    CHECK(bench_get(A1, in, 2) == 2 && in[0] == 0xFF && in[1] == 0xFF && strcmp(S1.log, "WR") == 0);
    S1.start = KW_I2C_T_ACK;
    CHECK(bench_put(A1, "\1\2", 2, 1) == 2 && strcmp(S1.log, "WRWwwP") == 0);
    quiet();
}

static void test_addresses(void)
{
    struct kw_i2c_target t3 = { .fn = scripted, .arg = &S2, .addr = 0x32 };

    two_targets();
    CHECK(KW_CFG_I2C_TARGET_SLOTS == 2 && kw_i2c_target_register(BUS, &t3) == KW_ENOMEM);
    CHECK(bench_put(A2, "\5", 1, 0) == 1 && bench_put(A1, "\6", 1, 1) == 1);        /* from one to the other
         * 한쪽에서 다른 쪽으로 */
    CHECK(strcmp(S2.log, "WwS") == 0 && strcmp(S1.log, "WwP") == 0 && S2.seen[0] == 5 && S1.seen[0] == 6);
    CHECK(S1.flags == KW_I2C_TF_RESTART && S1.addr == A1 && S2.flags == 0u);
    CHECK(kw_i2c_target_unregister(BUS, &T2) == KW_OK);

    /* a group of addresses, a general call
     * 주소 그룹과 일반 호출 */
    t3.mask = 0x03;                                 /* 0x30 to 0x33: T1 answers to one of them
                                                     * 0x30~0x33 중 하나에 T1이 응답한다. */
    CHECK(kw_i2c_target_register(BUS, &t3) == KW_EBUSY);
    t3.addr = 0x50;
    t3.flags = KW_I2C_TGT_GENCALL;
    CHECK(kw_i2c_target_register(BUS, &t3) == KW_OK);
    script_reset();
    CHECK(bench_put(0x53, "\7", 1, 1) == 1 && S2.addr == 0x53u && bench_start(0x54, 0) == 0);
    bench_stop_condition();
    CHECK(bench_put(0, "\6", 1, 1) == 1 && S2.addr == 0u && S2.flags == KW_I2C_TF_GENCALL && bench_start(0, 1) == 0);
    bench_stop_condition();
    CHECK(strcmp(S2.log, "WwPWwP") == 0 && S1.log[0] == '\0');
    CHECK(kw_i2c_target_unregister(BUS, &T1) == KW_OK);
    T1.flags = KW_I2C_TGT_GENCALL;                  /* two would answer to it / 두 대상이 같은 주소에 응답하게 된다. */
    CHECK(kw_i2c_target_register(BUS, &T1) == KW_EBUSY);
    T1.flags = 0;                                   /* also when address 0 is an own address of one
                                                     * 한쪽의 자체 주소가 0인 경우도 마찬가지다. */
    T1.addr = 0;
    CHECK(kw_i2c_target_register(BUS, &T1) == KW_EBUSY);
    T1.addr = 0x02;
    T1.mask = 0x03;
    CHECK(kw_i2c_target_register(BUS, &T1) == KW_EBUSY);
    T1.addr = A1;
    T1.mask = 0;
    T1.flags = 0x80;
    CHECK(kw_i2c_target_register(BUS, &T1) == KW_EINVAL);
    CHECK(kw_i2c_target_unregister(BUS, &t3) == KW_OK);

    /* what the controller cannot do is refused
     * 컨트롤러가 지원하지 않는 것은 거부된다. */
    DATA->bus.tcaps = KW_I2C_TCAP_HOLD;
    CHECK(kw_i2c_target_register(BUS, &t3) == KW_ENOTSUP);
    t3.mask = 0;
    CHECK(kw_i2c_target_register(BUS, &t3) == KW_ENOTSUP);
    t3.flags = KW_I2C_TGT_WAKE;
    CHECK(kw_i2c_target_register(BUS, &t3) == KW_ENOTSUP);
    t3.flags = 0;
    CHECK(kw_i2c_target_register(BUS, &t3) == KW_OK && kw_i2c_target_unregister(BUS, &t3) == KW_OK);
    CHECK(BUS->state->refs == 0u);
    quiet();
}

/* ---- holds ---------------------------------------------------------------------------------------------------
 * 클록 유지 */
static enum { H_REPLY, H_REFUSE, H_TIME, H_ERROR, H_CUT, H_UNREGISTER } how;
static uint32_t held_token;
static int nholds;

static void end_hold(void)
{
    uint8_t *data = S1.out + 4;
    uint32_t key;

    nholds++;
    held_token = S1.token;
    CHECK(kw_i2c_target_active(&DATA->bus));
    CHECK(kw_i2c_write(BUS, ADDR, "\x10", 1) == KW_EBUSY);          /* at once: no time has passed
         * 즉시 처리해 시간이 지나지 않았다. */
    CHECK(kw_i2c_target_reply(BUS, held_token + 1u, KW_I2C_T_ACK, NULL, 0) == KW_ENOENT);
    CHECK(kw_i2c_target_reply(BUS, held_token, KW_I2C_T_HOLD, NULL, 0) == KW_EINVAL);
    CHECK(kw_i2c_target_reply(BUS, held_token, KW_I2C_T_ACK, data, 65536u) == KW_EINVAL);
    CHECK(kw_i2c_target_cut(BUS, &T2) == KW_ENOENT);
    /* another address may go and come meanwhile: the cause that waits stays silent
     * 그사이 다른 주소는 해제되고 등록될 수 있다. 대기 중인 원인은 계속 인터럽트를 내지 않는다. */
    CHECK(kw_i2c_target_unregister(BUS, &T2) == KW_OK && kw_i2c_target_register(BUS, &T2) == KW_OK);
    CHECK(!(kw_regfile_get(&hw.regs, XI2C_CTRL) & XI2C_CTRL_TIE) && DATA->held != 0u);
    switch (how) {
    case H_REPLY:
    case H_REFUSE:
        key = kw_irq_lock();                        /* any context: here with interrupts masked
                                                     * 모든 실행 문맥에서 가능하다. 여기서는 인터럽트를 마스킹했다. */
        CHECK(kw_i2c_target_reply(BUS, held_token, how == H_REPLY ? KW_I2C_T_ACK : KW_EPERM, data, 2) == KW_OK);
        kw_irq_unlock(key);
        break;
    case H_TIME:
        bench_pass_ms(KW_CFG_I2C_TARGET_HOLD_MS - 1u);
        CHECK(DATA->held != 0u);                    /* not a moment too early / 조금도 일찍 끝나지 않는다. */
        bench_pass_ms(4);
        break;
    case H_ERROR:
        bench_error();
        break;
    case H_CUT:
        CHECK(kw_i2c_target_cut(BUS, &T1) == KW_OK && kw_i2c_target_cut(BUS, &T1) == KW_ENOENT);
        break;
    default:
        CHECK(kw_i2c_target_unregister(BUS, &T1) == KW_OK);
        break;
    }
    CHECK(DATA->held == 0u && kw_i2c_target_reply(BUS, held_token, KW_I2C_T_ACK, data, 2) == KW_ENOENT);
}

/* One hold at `event`, ended as `h` says. Checks what the handler was told.
 * `event`에서 클록을 한 번 잡고 `h`가 지정한 방식으로 끝낸다. 핸들러가 받은 내용을 검사한다. */
static void hold_case(uint32_t event, int read, int h, const char *log)
{
    int ack;

    two_targets();
    how = h;
    nholds = 0;
    bench_on_hold = end_hold;
    S1.start = event == KW_I2C_TEV_START ? KW_I2C_T_HOLD : KW_I2C_T_ACK;
    S1.rx = event == KW_I2C_TEV_RX ? KW_I2C_T_HOLD : KW_I2C_T_ACK;
    S1.tx = event == KW_I2C_TEV_TX ? KW_I2C_T_HOLD : KW_I2C_T_ACK;
    if (event == KW_I2C_TEV_TX)
        S1.out_len = 0;                             /* none at START: the first byte is asked for with TX
                                                     * START 때는 없어 첫 바이트를 TX로 요청한다. */
    ack = bench_start(A1, read);
    CHECK(ack == !(event == KW_I2C_TEV_START && h != H_REPLY) || h == H_ERROR);
    if (event == KW_I2C_TEV_RX) {
        ack = bench_write(0x77);
        CHECK(ack == (h == H_REPLY));
    }
    CHECK(nholds == 1);
    S1.rx = KW_I2C_T_ACK;
    S1.out_len = 1;
    S1.tx = KW_I2C_T_ACK;
    if (h == H_REPLY && read)
        CHECK(bench_read(1) == 0xD4 && bench_read(0) == 0xD5);      /* the two bytes of the answer / 응답의 두 바이트 */
    else if (event == KW_I2C_TEV_TX && h != H_ERROR)
        CHECK(bench_read(1) == 0xFF && bench_read(0) == 0xFF);      /* refused to the end / 끝까지 거부한다. */
    else if (event == KW_I2C_TEV_RX && h > H_ERROR)
        CHECK(bench_write(0x78) == 0);
    if (!bench_broken)
        bench_stop_condition();
    if (strcmp(S1.log, log) != 0)
        printf("event %u read %d how %d: %s, expected %s\n", (unsigned)event, read, h, S1.log, log);
    CHECK(strcmp(S1.log, log) == 0);
    CHECK(stats().hold_timeout == (h == H_TIME) && stats().errors == (h == H_ERROR));
    CHECK((BUS->state->refs == 1u) == (h == H_UNREGISTER));
    quiet();
    /* the address is as good as before, unless it was given back
     * 반납하지 않은 주소라면 이전처럼 사용 가능하다. */
    script_reset();
    CHECK(bench_put(A1, "\1", 1, 1) == (h != H_UNREGISTER) && strcmp(S1.log, h != H_UNREGISTER ? "WwP" : "") == 0);
    CHECK(kw_sim_violations == 0u);
}

static void test_holds(void)
{
    hold_case(KW_I2C_TEV_START, 0, H_REPLY, "WP");
    hold_case(KW_I2C_TEV_START, 0, H_REFUSE, "W");
    hold_case(KW_I2C_TEV_START, 0, H_TIME, "WT");
    hold_case(KW_I2C_TEV_START, 0, H_ERROR, "WE");
    hold_case(KW_I2C_TEV_START, 0, H_CUT, "W");
    hold_case(KW_I2C_TEV_START, 0, H_UNREGISTER, "W");
    hold_case(KW_I2C_TEV_START, 1, H_REPLY, "RP");
    hold_case(KW_I2C_TEV_START, 1, H_REFUSE, "R");
    hold_case(KW_I2C_TEV_START, 1, H_TIME, "RT");
    hold_case(KW_I2C_TEV_START, 1, H_ERROR, "RE");
    hold_case(KW_I2C_TEV_START, 1, H_CUT, "R");
    hold_case(KW_I2C_TEV_START, 1, H_UNREGISTER, "R");
    hold_case(KW_I2C_TEV_RX, 0, H_REPLY, "WwP");
    hold_case(KW_I2C_TEV_RX, 0, H_REFUSE, "WwP");
    hold_case(KW_I2C_TEV_RX, 0, H_TIME, "WwT");
    hold_case(KW_I2C_TEV_RX, 0, H_ERROR, "WwE");
    hold_case(KW_I2C_TEV_RX, 0, H_CUT, "Ww");
    hold_case(KW_I2C_TEV_RX, 0, H_UNREGISTER, "Ww");
    hold_case(KW_I2C_TEV_TX, 1, H_REPLY, "RrP");
    hold_case(KW_I2C_TEV_TX, 1, H_REFUSE, "RrP");
    hold_case(KW_I2C_TEV_TX, 1, H_TIME, "RrT");
    hold_case(KW_I2C_TEV_TX, 1, H_ERROR, "RrE");
    hold_case(KW_I2C_TEV_TX, 1, H_CUT, "Rr");
    hold_case(KW_I2C_TEV_TX, 1, H_UNREGISTER, "Rr");
}

static void test_hold_limit(void)
{
    uint64_t t0;

    /* hold_ms of the target, not the default
     * 기본값 대신 타깃의 hold_ms를 쓴다. */
    two_targets();
    S2.start = KW_I2C_T_HOLD;
    t0 = kw_sim_time_us();
    other_begin(XI2C_EXT_START, A2 << 1);
    CHECK(other_wait() == 0 && strcmp(S2.log, "WT") == 0);
    CHECK(kw_sim_time_us() - t0 >= 5000u && kw_sim_time_us() - t0 <= 8000u);
    other_stop();
    /* a controller that cannot hold refuses instead, and counts it
     * 클록을 잡을 수 없는 컨트롤러는 대신 거부하고 횟수를 센다. */
    DATA->bus.tcaps &= (uint8_t)~KW_I2C_TCAP_HOLD;
    script_reset();
    S1.start = KW_I2C_T_HOLD;
    CHECK(bench_put(A1, "\1", 1, 1) == 0 && strcmp(S1.log, "W") == 0 && stats().refused == 1u);
    script_reset();
    S1.rx = KW_I2C_T_HOLD;
    CHECK(bench_put(A1, "\1", 1, 1) == 0 && strcmp(S1.log, "WwP") == 0 && stats().refused == 2u);
    CHECK(kw_i2c_target_reply(BUS, S1.token, KW_I2C_T_ACK, NULL, 0) == KW_ENOENT);
    quiet();
}

/* The bus breaks off and the answer comes before the handler has seen it: it goes nowhere, least of all to the next address.
 * 버스에서 교환이 끊긴 뒤 핸들러가 이를 확인하기 전에 응답이 온다. 이 응답은 다음 주소를 포함해 어디에도 가지 않는다. */
/* The token that comes with END names no hold: a handler that passes it on all the same does not answer the next exchange.
 * END와 함께 오는 토큰은 어떤 클록 유지도 가리키지 않는다. 그래도 핸들러가 넘긴 경우 다음 교환에 응답하지 못하게 한다. */
static uint32_t end_token;
static void answer_with_end_token(void)
{
    CHECK(S1.token != end_token && kw_i2c_target_reply(BUS, end_token, KW_I2C_T_ACK, NULL, 0) == KW_ENOENT);
    CHECK(DATA->held != 0u && kw_i2c_target_reply(BUS, S1.token, KW_I2C_T_ACK, S1.out, 1) == KW_OK);
}
static void test_end_token(void)
{
    two_targets();
    CHECK(bench_put(A1, "\5", 1, 1) == 1);
    end_token = S1.token;
    S1.start = KW_I2C_T_HOLD;
    bench_on_hold = answer_with_end_token;
    CHECK(bench_start(A1, 1) == 1 && bench_read(0) == 0xD0);
    bench_stop_condition();
    quiet();
}

static void answer_behind_error(void)
{
    uint32_t key = kw_irq_lock();
    int r;

    other_begin(XI2C_EXT_ERROR, 0);
    while (!xi2c_model_ext_done(&hw, &r))
        kw_sim_time_advance(1);
    other_begin(XI2C_EXT_START, A2 << 1);               /* and the next exchange has begun / 다음 교환이 이미 시작되었다. */
    kw_sim_time_advance(1);
    CHECK(kw_i2c_target_reply(BUS, S1.token, KW_I2C_T_ACK, NULL, 0) == KW_OK);
    CHECK(S1.log[2] == '\0' && S2.log[0] == '\0');
    kw_irq_unlock(key);
}

static void test_answer_behind_error(void)
{
    two_targets();
    S1.rx = KW_I2C_T_HOLD;
    S2.start = KW_I2C_T_NACK;
    bench_on_hold = answer_behind_error;
    CHECK(bench_start(A1, 0) == 1 && bench_write(1) == 0);      /* what bench_write() sees is the refusal of A2
                                                                 * bench_write()에 보이는 것은 A2의 거부다. */
    bench_stop_condition();
    CHECK(strcmp(S1.log, "WwE") == 0 && strcmp(S2.log, "W") == 0 && S1.count == 1u);
    quiet();
}

/* ---- errors of the bus -------------------------------------------------------------------------------------------
 * 버스 오류 */
static void test_errors(void)
{
    uint32_t key;

    two_targets();
    CHECK(bench_put(A1, "\1\2", 2, 0) == 2);
    bench_error();
    CHECK(strcmp(S1.log, "WwwE") == 0 && S1.count == 2u && stats().errors == 1u);
    quiet();

    /* Overrun: the other controller does not wait for the clock and the handler comes too late. The byte is not reported, the
     * exchange ends with KW_EIO, and the next one is complete.
     * 오버런이다. 상대 컨트롤러가 클록을 기다리지 않고 핸들러는 너무 늦게 온다. 바이트는 보고되지 않고 교환은 KW_EIO로 끝나며
     * 다음 교환은 온전하다. */
    two_targets();
    hw.late_us = 50;
    CHECK(bench_start(A1, 0) == 1 && bench_write(1) == 1);
    key = kw_irq_lock();
    other_begin(XI2C_EXT_WRITE, 2);
    kw_sim_time_advance(20);
    kw_sim_time_advance(100);
    kw_irq_unlock(key);
    CHECK(other_wait() == 0);
    CHECK(strcmp(S1.log, "WwE") == 0 && S1.count == 1u && stats().errors == 1u);
    script_reset();
    CHECK(bench_put(A1, "\3", 1, 1) == 1 && strcmp(S1.log, "WwP") == 0 && S1.seen[0] == 3);
    quiet();
}

/* ---- both roles ------------------------------------------------------------------------------------------------------
 * 두 역할 */
static int begun;
static void begin_other(void *arg)
{
    (void)arg;
    begun = 1;
    other_begin(XI2C_EXT_START, A1 << 1);
}

static void test_both_roles(void)
{
    uint32_t n = 0, won = 0, lost = 0, busy = 0;
    int r;

    /* The other controller addresses us while we start a transfer: at every register access of ours. We were first, or we
     * lose the bus, or we see it busy; and the other one gets its answer in any case.
     * 전송을 시작할 때 상대 컨트롤러가 우리에게 주소를 보내는 시점을 모든 레지스터 접근 위치에서 시험한다. 우리가 먼저
     * 보내거나 버스 중재에서 지거나 버스가 사용 중인 것을 본다. 어떤 경우에도 상대는 응답을 받는다. */
    for (;;) {
        two_targets();
        begun = 0;
        kw_sim_at_access(++n, begin_other, NULL);
        r = kw_i2c_write(BUS, ADDR, "\x10", 1);
        if (!begun)
            break;                                  /* the transfer has fewer accesses / 전송의 접근 횟수가 더 적다. */
        CHECK(r == KW_OK || r == KW_EAGAIN || r == KW_EBUSY);
        won += r == KW_OK;
        lost += r == KW_EAGAIN;
        busy += r == KW_EBUSY;
        CHECK(other_wait() == 1 && other_write(9) == 1);
        other_stop();
        CHECK(strcmp(S1.log, "WwP") == 0 && S1.seen[0] == 9);
        quiet();
    }
    printf("addressed while a transfer begins: %u won, %u lost, %u busy\n", (unsigned)won, (unsigned)lost,
           (unsigned)busy);
    CHECK(won > 0u && lost > 0u);
}

/* ---- power ----------------------------------------------------------------------------------------------------------------
 * 전원 */
static void test_power(void)
{
    uint8_t in[2];

    two_targets();
    CHECK(kw_pm_suspend() == KW_EBUSY && kw_i2c_target_unregister(BUS, &T2) == KW_OK && kw_pm_suspend() == KW_EBUSY);
    CHECK(kw_i2c_target_unregister(BUS, &T1) == KW_OK);
    T1.flags = KW_I2C_TGT_WAKE;
    CHECK(kw_i2c_target_register(BUS, &T1) == KW_OK);
    CHECK(kw_i2c_set_speed(BUS, 400000) == KW_OK);

    /* not while an exchange is open, not even with the flag
     * 교환이 열려 있으면 플래그가 있어도 안 된다. */
    CHECK(bench_start(A1, 0) == 1 && kw_pm_suspend() == KW_EBUSY && bench_write(1) == 1);
    bench_stop_condition();
    CHECK(strcmp(S1.log, "WwP") == 0);

    /* asleep: the address asks for the system, the clock is held until the controller is back, and nothing is lost
     * 절전 중 주소가 시스템을 깨우도록 요청한다. 컨트롤러가 돌아올 때까지 클록을 유지하고 아무것도 잃지 않는다. */
    script_reset();
    CHECK(kw_pm_suspend() == KW_OK && simclk_on[BUS_CLOCK] == 0 && hw.wake == 0u);
    CHECK(kw_i2c_write(BUS, ADDR, "\x10", 1) == KW_ENODEV);
    other_begin(XI2C_EXT_START, A1 << 1 | 1u);
    bench_pass_ms(100);
    CHECK(hw.wake == 1u && hw.ext != XI2C_EXT_NONE && S1.log[0] == '\0');
    CHECK(kw_pm_resume() == 0 && other_wait() == 1 && hw.wake == 0u && simclk_on[BUS_CLOCK] == 1);
    in[0] = (uint8_t)other_read(0);
    other_stop();
    CHECK(in[0] == 0xD0 && strcmp(S1.log, "RP") == 0);
    CHECK(kw_regfile_get(&hw.regs, XI2C_CLKDIV) == 9u);     /* the speed in force / 적용 중인 속도 */
    quiet();

    /* one of two without the flag keeps the system awake; unregistered while it sleeps, it is gone afterwards
     * 둘 중 하나에 플래그가 없어도 시스템은 깨어 있다. 절전 중에 등록을 해제하면 이후에도 사라진 상태다. */
    CHECK(kw_i2c_target_register(BUS, &T2) == KW_OK && kw_pm_suspend() == KW_EBUSY);
    CHECK(kw_i2c_target_unregister(BUS, &T2) == KW_OK && kw_pm_suspend() == KW_OK);
    CHECK(kw_i2c_target_unregister(BUS, &T1) == KW_OK && kw_pm_resume() == 0);
    CHECK(bench_start(A1, 0) == 0);
    bench_stop_condition();
    CHECK(BUS->state->refs == 0u);
    quiet();

    /* addressed at every register access of a suspend: it is refused, or the address waits until the resume
     * 중단 과정의 모든 레지스터 접근 지점에서 주소를 보낸다. 주소가 거부되거나 재개할 때까지 기다린다. */
    {
        uint32_t n = 0, asleep = 0, r;

        for (;;) {
            two_targets();
            CHECK(kw_i2c_target_unregister(BUS, &T1) == KW_OK && kw_i2c_target_unregister(BUS, &T2) == KW_OK);
            T1.flags = T2.flags = KW_I2C_TGT_WAKE;
            CHECK(kw_i2c_target_register(BUS, &T1) == KW_OK && kw_i2c_target_register(BUS, &T2) == KW_OK);
            begun = 0;
            kw_sim_at_access(++n, begin_other, NULL);
            kw_sim_time_advance(1);
            r = (uint32_t)kw_pm_suspend();
            if (!begun)
                break;
            CHECK(r == (uint32_t)KW_OK || r == (uint32_t)KW_EBUSY);
            bench_pass_ms(2);
            if (r == (uint32_t)KW_OK) {
                asleep++;
                CHECK(hw.wake == 1u && S1.log[0] == '\0' && clockless == 0u);
                CHECK(kw_i2c_target_unregister(BUS, &T2) == KW_OK && kw_pm_resume() == 0);
                CHECK(kw_regfile_get(&hw.regs, XI2C_OWN(1)) == 0u);     /* gone while it slept / 잠든 사이에 사라졌다. */
            }
            CHECK(other_wait() == 1 && other_write(7) == 1);
            other_stop();
            CHECK(strcmp(S1.log, "WwP") == 0);
            quiet();
        }
        CHECK(asleep > 0u);
        CHECK(kw_pm_resume() == 0);
    }
}

/* ---- a random controller ----------------------------------------------------------------------------------------------
 * 무작위 컨트롤러 */
#define STREAM(i) ((uint8_t)((i) * 7u + 3u))
static struct rec {
    int live;                       /* a START was accepted and its END has not come
                                     * START를 받아들였고 아직 해당 END가 오지 않았다. */
    int starts, ends, events;
    uint8_t rx[64];
    int nrx;                        /* bytes that the handler was given / 핸들러가 받은 바이트 수 */
    int given;                      /* bytes of the stream handed out / 전달한 스트림의 바이트 수 */
    int refused;                    /* it has said: no more data / 데이터가 더 없다고 알렸다. */
    int rx_calls, rx_verdict;
    int end_status, end_count, end_len;
    int held, later;
    uint32_t token, held_ev;
    uint8_t room[8], out[8];
    int out_len;
    int flags;
} R[2];
static struct kw_i2c_target RT[2];
static int registered[2];
static unsigned long n_reply, n_timeout, n_cut, n_unregister, n_error, n_ex, n_bytes;
static int now;                     /* target of the exchange that the controller runs / 컨트롤러가 실행하는 교환의 타깃 */
static int dead;                    /* the rest of it is refused / 나머지는 거부된다. */
static uint32_t old_token;

static void next_block(struct rec *r, uint8_t **buf, uint16_t *len)
{
    int k = 1 + (int)(rnd() % 5u), i;

    for (i = 0; i < k; i++)
        r->out[i] = STREAM((uint32_t)(r->given + i));
    r->out_len = k;
    r->given += k;
    *buf = r->out;
    *len = (uint16_t)k;
}

static int random_verdict(struct rec *r, uint32_t ev)
{
    uint32_t v = rnd() % 12u;

    if (v == 0u)
        return KW_I2C_T_NACK;
    if (v > 2u)
        return KW_I2C_T_ACK;
    r->held = 1;
    r->held_ev = ev;
    r->later = rnd() % 4u == 0u ? KW_I2C_T_NACK : KW_I2C_T_ACK;
    return KW_I2C_T_HOLD;
}

static int random_target(void *arg, uint32_t ev, struct kw_i2c_txn *x)
{
    struct rec *r = arg;
    int s = (int)(r - R), v;

    CHECK(DATA->bus.irq_lock.locked == 1u && registered[s]);        /* never behind the unregister
         * 등록 해제 뒤에는 절대 실행하지 않는다. */
    CHECK(DATA->bus.tgt[x->slot] == &RT[s] && x->bus == BUS);
    r->events++;
    r->token = x->token;
    CHECK(x->token != 0u);
    switch (ev) {
    case KW_I2C_TEV_START:
        CHECK(!r->live && !R[!s].live);                             /* the END of the one before has come
             * 앞 교환의 END가 왔다. */
        CHECK(x->addr == RT[s].addr);
        r->starts++;
        r->nrx = r->given = r->refused = 0;
        r->flags = x->flags;
        v = random_verdict(r, ev);
        if (v >= 0) {
            r->live = 1;
            if (!(x->flags & KW_I2C_TF_READ) && rnd() % 2u) {
                x->buf = r->room;
                x->len = (uint16_t)(1u + rnd() % 7u);
            } else if ((x->flags & KW_I2C_TF_READ) && v == KW_I2C_T_ACK && rnd() % 2u) {
                next_block(r, &x->buf, &x->len);
            }
        }
        return v;
    case KW_I2C_TEV_RX:
        CHECK(r->live && x->len >= 1u && r->nrx + x->len <= (int)sizeof r->rx);
        memcpy(r->rx + r->nrx, x->buf, x->len);
        r->nrx += x->len;
        CHECK(x->count == r->nrx);
        r->rx_calls++;
        v = random_verdict(r, ev);
        r->rx_verdict = v;
        if (rnd() % 2u) {
            x->buf = r->room;
            x->len = (uint16_t)(1u + rnd() % 7u);
        }
        return v;
    case KW_I2C_TEV_TX:
        CHECK(r->live && !r->refused && x->count == r->given);
        v = random_verdict(r, ev);
        if (v == KW_I2C_T_ACK)
            next_block(r, &x->buf, &x->len);
        else if (v < 0)
            r->refused = 1;
        return v;
    default:
        CHECK(r->live);
        r->live = 0;
        r->held = 0;
        r->ends++;
        r->end_status = x->status;
        r->end_count = x->count;
        r->end_len = x->len;
        if (!(x->flags & KW_I2C_TF_READ)) {
            memcpy(r->rx + r->nrx, x->buf, x->len);
            r->nrx += x->len;
        }
        return 0;
    }
}

/* The clock is held: a thread, the timer, the bus or the owner of the registration does something about it.
 * 클록을 잡고 있다. 스레드, 타이머, 버스 또는 등록한 쪽이 처리한다. */
static void random_hold(void)
{
    struct rec *r = &R[now];
    uint32_t pick = rnd() % 12u, token = r->token;
    int ends = r->ends;
    uint8_t *buf = NULL;
    uint16_t len = 0;

    CHECK(r->held && DATA->bus.irq_lock.locked == 0u);
    CHECK(kw_i2c_target_reply(BUS, token + 1u, KW_I2C_T_ACK, NULL, 0u) == KW_ENOENT);
    CHECK(old_token == 0u || kw_i2c_target_reply(BUS, old_token, KW_I2C_T_ACK, NULL, 0u) == KW_ENOENT);
    old_token = token;
    DATA->bus.hold.cb(DATA->bus.hold.arg);          /* the callback of the timer of an earlier hold, still on its way
                                                     * 이전 클록 유지의 타이머 콜백이 아직 도착하지 않았다. */
    CHECK(r->ends == ends && DATA->held != 0u);
    r->held = 0;
    if (pick < 7u) {
        if (r->held_ev == KW_I2C_TEV_TX || (r->held_ev == KW_I2C_TEV_START && (r->flags & KW_I2C_TF_READ) && rnd() % 2u)) {
            if (r->later >= 0)
                next_block(r, &buf, &len);
            else if (r->held_ev == KW_I2C_TEV_TX)
                r->refused = 1;
        }
        if (r->held_ev == KW_I2C_TEV_START && r->later < 0) {
            r->live = 0;
            dead = 1;
        }
        if (r->held_ev == KW_I2C_TEV_RX)
            r->rx_verdict = r->later;
        CHECK(kw_i2c_target_reply(BUS, token, r->later, buf, len) == KW_OK);
        n_reply++;
    } else if (pick < 9u) {
        bench_pass_ms((RT[now].hold_ms != 0u ? RT[now].hold_ms : KW_CFG_I2C_TARGET_HOLD_MS) + 3u);
        CHECK(r->ends == ends + 1 && r->end_status == KW_ETIMEOUT && !r->live && r->end_len == 0);
        CHECK(r->end_count == ((r->flags & KW_I2C_TF_READ) ? r->given : r->nrx));
        dead = 1;
        n_timeout++;
    } else if (pick == 9u) {
        CHECK(kw_i2c_target_cut(BUS, &RT[now]) == KW_OK && r->ends == ends);
        r->live = 0;
        dead = 1;
        n_cut++;
    } else if (pick == 10u) {
        CHECK(kw_i2c_target_unregister(BUS, &RT[now]) == KW_OK && r->ends == ends);
        registered[now] = 0;
        r->live = 0;
        dead = 1;
        n_unregister++;
    } else {
        bench_error();
        CHECK(r->ends == ends + 1 && r->end_status == KW_EIO && !r->live && r->end_len == 0);
        CHECK(r->end_count == ((r->flags & KW_I2C_TF_READ) ? r->given : r->nrx));
        dead = 1;
        n_error++;
    }
    /* That hold is over. Behind an address the next question may have been asked, and may be held, already.
     * 그 클록 유지는 끝났다. 주소 뒤에는 이미 다음 요청을 보내고 다시 클록을 잡았을 수 있다. */
    CHECK(DATA->held == 0u || r->token != token);
    CHECK(kw_i2c_target_reply(BUS, token, KW_I2C_T_ACK, NULL, 0u) == KW_ENOENT);
}

static void end_checks(const struct rec *r, int rd, const uint8_t *sent, int nsent, int nread, int status)
{
    int got = nread < r->given ? nread : r->given;

    if (dead)
        return;
    CHECK(!r->live && r->ends == 1 && r->end_status == status);
    if (!rd)
        CHECK(r->nrx == nsent && memcmp(r->rx, sent, (size_t)nsent) == 0 && r->end_count == nsent);
    else
        CHECK(r->end_count == got && r->end_len <= r->out_len);     /* what really went out, also with a prefetch
             * 미리 가져온 경우도 포함해 실제로 나간 내용 */
}

static void exchange(void)
{
    static const uint32_t addrs[3] = { A1, A2, 0x55u };
    uint32_t a = addrs[rnd() % 3u];
    int rd = (int)(rnd() % 2u), s = a == A1 ? 0 : 1, n, i, ack, nsent = 0, nread = 0;
    struct rec *r = &R[s];
    uint8_t sent[16];

    for (i = 0; i < 2; i++) {
        if (!registered[i] && rnd() % 2u) {
            registered[i] = 1;
            CHECK(kw_i2c_target_register(BUS, &RT[i]) == KW_OK && kw_i2c_target_register(BUS, &RT[i]) == KW_EBUSY);
        }
        R[i].starts = R[i].ends = R[i].rx_calls = R[i].events = R[i].out_len = 0;
    }
    now = s;
    dead = 0;
    n_ex++;
    if (a == 0x55u || !registered[s]) {
        CHECK(!bench_start(a, rd) && R[0].events == 0 && R[1].events == 0);
        bench_stop_condition();
        return;
    }
    ack = bench_start(a, rd);
    CHECK(r->starts == 1);
    if (bench_broken)
        return;
    if (!r->live)
        dead = 1;                                   /* the handler has refused it / 핸들러가 거부했다. */
    CHECK(ack || (dead && !hw.auto_ack));
    n = ack ? (int)(rnd() % 13u) : 0;
    for (i = 0; i < n; i++) {
        int calls = r->rx_calls, was_dead = dead, last = i == n - 1 || rnd() % 8u == 0u, v;

        n_bytes++;
        if (!rd) {
            uint8_t b = (uint8_t)rnd();

            ack = bench_write(b);
            CHECK(!was_dead || (!ack && r->rx_calls == calls));
            if (!was_dead) {
                sent[nsent++] = b;
                CHECK(dead || ack == (r->rx_calls == calls || r->rx_verdict >= 0));
            }
        } else {
            v = bench_read(!last);
            CHECK(!was_dead || v == 0xFF);
            if (!was_dead) {
                CHECK(bench_broken || v == (nread < r->given ? STREAM((uint32_t)nread) : 0xFF));
                nread++;
            }
        }
        if (bench_broken)
            return;
        if (rd && last)
            break;
    }
    switch (rnd() % 8u) {
    case 0:
        bench_error();
        end_checks(r, rd, sent, nsent, nread, KW_EIO);
        break;
    case 1:
    case 2:
        (void)bench_start(0x55u, 0);                /* a repeated START to somebody else / 다른 장치로 보내는 반복 START */
        end_checks(r, rd, sent, nsent, nread, KW_I2C_END_RESTART);
        bench_stop_condition();
        break;
    default:
        bench_stop_condition();
        end_checks(r, rd, sent, nsent, nread, KW_I2C_END_STOP);
        break;
    }
    CHECK(!R[0].live && !R[1].live && DATA->bus.irq_lock.locked == 0u);
    if (registered[s] && rnd() % 16u == 0u) {
        CHECK(kw_i2c_target_unregister(BUS, &RT[s]) == KW_OK && kw_i2c_target_unregister(BUS, &RT[s]) == KW_ENOENT);
        registered[s] = 0;
    }
}

static void test_random(int rounds)
{
    int mode, i;

    for (mode = 0; mode < 4; mode++) {
        bench_reset(mode & 1, mode >> 1);
        bench_on_hold = random_hold;
        memset(R, 0, sizeof R);
        registered[0] = registered[1] = 0;
        old_token = 0;
        RT[0] = (struct kw_i2c_target){ .fn = random_target, .arg = &R[0], .addr = A1 };
        RT[1] = (struct kw_i2c_target){ .fn = random_target, .arg = &R[1], .addr = A2, .hold_ms = 5 };
        for (i = 0; i < rounds; i++) {
            exchange();
            if (i % 64 == 0)
                quiet();                            /* a transfer of our own in between / 중간에 우리 쪽 전송을 한다. */
        }
        CHECK(kw_sim_violations == 0u && kw_irq_spurious == 0u);
    }
    printf("random: %lu exchanges, %lu bytes; holds: %lu answered, %lu timed out, %lu cut, %lu unregistered, %lu bus errors\n",
           n_ex, n_bytes, n_reply, n_timeout, n_cut, n_unregister, n_error);
    CHECK(n_ex >= 400000u && n_reply > 1000u && n_timeout > 300u && n_cut > 100u && n_unregister > 100u && n_error > 100u);
}

int main(void)
{
    test_blocks();
    test_refusals();
    test_addresses();
    test_holds();
    test_hold_limit();
    test_answer_behind_error();
    test_end_token();
    test_errors();
    test_both_roles();
    test_power();
    test_random(100000);
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
