/* Target protocols that are unlike the examples, written with the public headers only, on the real kernel:
 *
 *   a serial EEPROM of 2 KiB on eight addresses, whose page rolls over and which does not answer while it is programming;
 *   the block process call of SMBus: a question, a repeated START, an answer made by a thread, one check byte over both;
 *   sub-addresses of variable length (7 bits per byte).
 *
 * Then answers from several threads against STOP, bus errors, time-outs and unregister.
 * 실제 커널에서 공개 헤더만 써서 예제와 다른 타깃 프로토콜을 시험한다. 2 KiB 직렬 EEPROM은 주소 8개를 쓰며 페이지 안에서
 * 처음으로 돌아가고 프로그램 중에는 응답하지 않는다. SMBus 블록 프로세스 호출은 요청, 반복 START, 스레드가 만든 응답과 양쪽을
 * 아우르는 검사 바이트 하나로 구성된다. 가변 길이 하위 주소는 바이트당 7비트를 쓴다. 이어서 여러 스레드의 응답을 STOP, 버스
 * 오류, 시간 초과, 등록 해제와 경합시킨다. */
#include "i2c_world.h"
#include <kw/drivers/i2c_map.h>

void world_step(void) { (void)kw_thread_sleep(1); }

static int  get(const int *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static void set(int *p, int v) { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }
static void add(int *p) { (void)__atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); }

#define UNTIL(cond) do { \
        uint32_t left_ = 20000; \
        while (!(cond) && left_-- != 0u) \
            (void)kw_thread_sleep(1); \
        CHECK(cond); \
    } while (0)

const void *kw_mod_base(const void *addr);                  /* the module loader: every caller here is firmware
                                                             * 모듈 로더에서 여기의 모든 호출자는 펌웨어다. */
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }

void kw_test_boot(void)
{
    kw_sim_bus_reset();
    world_power_on();
}

/* Bytes to our address, without STOP: how many were acknowledged; -1: the address was refused.
 * STOP 없이 자체 주소로 보낸 바이트 중 ACK를 받은 수다. -1이면 주소가 거부되었다. */
static int put(uint32_t addr, const uint8_t *b, int n)
{
    int i = 0;

    if (other_start(addr, 0) != 1)
        return -1;
    while (i < n && other_write(b[i]) == 1)
        i++;
    return i;
}
static int take(uint32_t addr, uint8_t *b, int n)           /* START, n bytes, STOP; 0: refused
                                                             * START, n바이트, STOP 순이다. 0이면 거부되었다. */
{
    int i, ack = other_start(addr, 1) == 1;

    for (i = 0; ack && i < n; i++)
        b[i] = (uint8_t)other_read(i != n - 1);
    other_stop();
    return ack;
}

/* ---- a serial EEPROM -------------------------------------------------------------------------------------------------
 * 직렬 EEPROM */
#define EE_SIZE 2048u
#define EE_PAGE 16u
static struct eeprom {
    uint8_t  mem[EE_SIZE], latch[EE_PAGE];
    uint32_t bank, at, got;         /* address bits 10 to 8; pointer; got: bit n: byte n of the latch is new
                                     * 주소 비트 10~8과 포인터다. got의 비트 n은 래치의 바이트 n이 새 값임을 나타낸다. */
    uint8_t  word, named;
    int      busy;
    kw_sem_t go;
} ee;

static void ee_mark(const uint8_t *from, uint32_t n)
{
    while (n-- != 0u)
        ee.got |= 1u << (from++ - ee.latch);
}

static int ee_event(void *arg, uint32_t event, struct kw_i2c_txn *x)
{
    (void)arg;
    switch (event) {
    case KW_I2C_TEV_START:
        if (get(&ee.busy))
            return KW_I2C_T_NACK;
        ee.bank = (x->addr & 7u) << 8;
        ee.named = 0;
        ee.got = 0;
        if (x->flags & KW_I2C_TF_READ) {
            ee.at = ee.bank | (ee.at & 0xFFu);
            x->buf = ee.mem + ee.at;
            x->len = (uint16_t)(EE_SIZE - ee.at);
        } else {
            x->buf = &ee.word;
        }
        break;
    case KW_I2C_TEV_RX:
        if (ee.named) {
            ee_mark(x->buf, x->len);
            x->buf = ee.latch;                      /* the page rolls over / 페이지 안에서 처음으로 돌아간다. */
            x->len = EE_PAGE;
        } else {
            ee.named = 1;
            ee.at = ee.bank | ee.word;
            x->buf = ee.latch + ee.at % EE_PAGE;
            x->len = (uint16_t)(EE_PAGE - ee.at % EE_PAGE);
        }
        break;
    case KW_I2C_TEV_TX:                             /* behind the last byte comes the first one
                                                     * 마지막 바이트 뒤에 첫 바이트가 온다. */
        x->buf = ee.mem;
        x->len = EE_SIZE;
        break;
    default:
        if (x->flags & KW_I2C_TF_READ) {
            ee.at = (ee.at + x->count) % EE_SIZE;
        } else if (ee.named) {
            ee_mark(x->buf, x->len);
            if (ee.got != 0u && x->status == KW_I2C_END_STOP) {
                set(&ee.busy, 1);
                (void)kw_sem_give(&ee.go);
            }
        }
        break;
    }
    return KW_I2C_T_ACK;
}

static void ee_programmer(void *arg)
{
    uint32_t i;

    (void)arg;
    while (kw_sem_take(&ee.go, KW_FOREVER) == KW_OK) {
        (void)kw_thread_sleep(20);
        for (i = 0; i < EE_PAGE; i++)
            if (ee.got & 1u << i)
                ee.mem[(ee.at & ~(EE_PAGE - 1u)) + i] = ee.latch[i];
        set(&ee.busy, 0);
    }
}

static const struct kw_i2c_target ee_target = { .fn = ee_event, .addr = 0x50, .mask = 0x07 };

static void test_eeprom(void)
{
    uint8_t b[24];
    int i, polls = 0;

    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(BUS));
    memset(ee.mem, 0xFF, sizeof ee.mem);
    kw_sem_init(&ee.go, 0, 1);
    spawn("eeprom", ee_programmer, NULL, 6, KW_CORE(NCORES - 1));
    CHECK(kw_i2c_target_register(BUS, &ee_target) == KW_OK);
    /* 20 bytes from the 5th byte of a page of bank 3 on: the page rolls over and the last ones win
     * 뱅크 3의 한 페이지에서 다섯 번째 바이트부터 20바이트를 쓴다. 페이지 안에서 처음으로 돌아가 마지막에 쓴 값이 남는다. */
    b[0] = 0x44;
    for (i = 0; i < 20; i++)
        b[1 + i] = (uint8_t)(i + 1);
    CHECK(put(0x53, b, 21) == 21);
    other_stop();
    while (put(0x53, (const uint8_t *)"\x40", 1) != 1) {    /* the controller asks until the chip is back
                                                             * 칩이 복귀할 때까지 컨트롤러가 계속 요청한다. */
        CHECK(polls < 1000);
        polls++;
    }
    CHECK(polls > 0);
    CHECK(take(0x53, b, 18) == 1);                          /* repeated START: that write was only the pointer
                                                             * 반복 START가 왔으므로 그 쓰기는 포인터만 설정한 것이다. */
    CHECK(b[0] == 13 && b[3] == 16 && b[4] == 17 && b[7] == 20 && b[8] == 5 && b[15] == 12 && b[16] == 0xFF);
    CHECK(ee.mem[0x33F] == 0xFF && ee.mem[0x350] == 0xFF && !get(&ee.busy));
    CHECK(take(0x53, b, 1) == 1 && b[0] == 0xFF && ee.at == 0x353u);
    /* from the last cell to the first
     * 마지막 셀에서 첫 셀로 이동한다. */
    CHECK(put(0x50, (const uint8_t *)"\x00\x5A", 2) == 2);
    other_stop();
    UNTIL(!get(&ee.busy));
    CHECK(put(0x57, (const uint8_t *)"\xFF\xA5", 2) == 2);
    other_stop();
    UNTIL(!get(&ee.busy));
    CHECK(put(0x57, (const uint8_t *)"\xFF", 1) == 1 && take(0x57, b, 3) == 1);
    CHECK(b[0] == 0xA5 && b[1] == 0x5A && b[2] == 0xFF && ee.at == 2u);
    CHECK(kw_i2c_target_unregister(BUS, &ee_target) == KW_OK);
}

/* ---- block process call ----------------------------------------------------------------------------------------------
 * 블록 프로세스 호출 */
#define PC_MAX 12u                                          /* data bytes of a question or an answer
                                                             * 요청 또는 응답의 데이터 바이트 */
#define PC_ADDR 0x2A
static kw_msgq_t pc_q;
static uint32_t pc_mem[4][(sizeof(struct kw_i2c_rec) + PC_MAX + 7u) / 8u * 2u];
static int pc_answers, pc_late, pc_end;
/* 0xA5 | count | question[count], repeated START, count | answer[count] | check byte over all of it. The question is
 * PARA, so the frame stays open for the read.
 * 0xA5 | count | question[count], 반복 START, count | answer[count] | 전체 검사 바이트 순이다. 요청이 PARA이므로 읽기를 위해
 * 프레임을 열어 둔다. */
static int pc_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    if (ev == KW_I2C_AT_LEN) {
        if (f->len == 0u || f->len > PC_MAX)
            return KW_I2C_T_NACK;
        kw_i2c_frame_set(f, f->len, 0u);
        return KW_I2C_T_ACK;
    }
    return f->p == 0u ? KW_I2C_T_NACK : kw_i2c_do_msgq(f, ev);      /* a read without a question / 요청 없이 읽기 */
}
static const struct kw_i2c_cmd pc_cmds[] = {
    { .sub = 0xA5, .flags = KW_I2C_C_R | KW_I2C_C_HOLD, .len = 1, .at = KW_I2C_AT_LEN | KW_I2C_AT_READ, .fn = pc_fn, .obj = &pc_q },
};
static const struct kw_i2c_unit pc_unit = { .cmds = pc_cmds, .n = 1, .sub_len = 1 };
static struct kw_i2c_port pc_port;
static struct kw_i2c_use pc_use;
static uint8_t pc_room[2u * PC_MAX + 6u];

static int pc_start(void)
{
    int r = kw_i2c_port_bind(&pc_port, BUS, &(struct kw_i2c_target){ .addr = PC_ADDR }, pc_room, sizeof pc_room);

    return r == KW_OK ? kw_i2c_port_attach(&pc_port, &pc_use, &pc_unit, NULL, 0) : r;
}

static uint8_t pec(uint32_t c, const uint8_t *b, uint32_t n)
{
    uint32_t k;

    while (n-- != 0u)
        for (c ^= *b++, k = 0; k < 8u; k++)
            c = (c & 0x80u) ? (c << 1 ^ 0x107u) : c << 1;
    return (uint8_t)c;
}

/* Makes the answer in the room of the port, behind the bytes that the check byte has to cover.
 * 검사 바이트의 계산에 포함할 바이트 뒤쪽의 포트 공간에 응답을 만든다. */
static void pc_server(void *arg)
{
    union { struct kw_i2c_rec rec; uint32_t room[sizeof pc_mem[0] / 4u]; } m;
    const uint8_t *q = (const uint8_t *)&m + offsetof(struct kw_i2c_rec, data);
    struct kw_i2c_frame *f = &pc_port.f;
    uint32_t i, n;
    uint8_t *a;

    (void)arg;
    for (;;) {
        if (kw_msgq_recv(&pc_q, &m, 20) != KW_OK) {
            if (get(&pc_end))
                break;
            continue;
        }
        n = m.rec.len;
        a = kw_i2c_frame_room(f);
        a[0] = (uint8_t)n;
        for (i = 0; i < n; i++)
            a[1u + i] = (uint8_t)(q[n - 1u - i] ^ 0x5Au);
        a[1u + n] = kw_i2c_pec(0, f->b, f->n + n + 1u);
        kw_i2c_frame_send(f, a, n + 2u);
        add(kw_i2c_frame_reply(m.rec.port, m.rec.token, KW_I2C_T_ACK) == KW_OK ? &pc_answers : &pc_late);
    }
    (void)kw_sem_give(&done);
}

static uint32_t rnd(void)
{
    static uint32_t s = 2463534242u;

    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

static void test_process_call(void)
{
    uint8_t t[2u * PC_MAX + 8u] = { PC_ADDR << 1, 0xA5 };
    uint32_t i, k, n;

    kw_msgq_init(&pc_q, pc_mem, sizeof pc_mem[0], 4);
    CHECK(pc_start() == KW_OK);
    spawn("process", pc_server, NULL, 7, KW_AFFINITY_ANY);
    for (i = 0; i < 200u; i++) {
        n = 1u + rnd() % PC_MAX;
        t[2] = (uint8_t)n;
        for (k = 0; k < n; k++)
            t[3u + k] = (uint8_t)rnd();
        t[3u + n] = PC_ADDR << 1 | 1u;
        CHECK(put(PC_ADDR, t + 1, (int)n + 2) == (int)n + 2 && take(PC_ADDR, t + 4u + n, (int)n + 2) == 1);
        CHECK(t[4u + n] == n && t[5u + n] == (uint8_t)(t[2u + n] ^ 0x5Au) && pec(0u, t, 2u * n + 6u) == 0u);
    }
    CHECK(put(PC_ADDR, (const uint8_t *)"\xA5\x03\x01", 3) == 3 && take(PC_ADDR, t, 1) == 0);      /* a count that is wrong
         * 잘못된 개수 */
    CHECK(put(PC_ADDR, (const uint8_t *)"\xA5\x0D", 2) == 1);
    other_stop();
    set(&pc_end, 1);
    wait_done(1);
    CHECK(pc_answers == 200 && pc_late == 0 && pc_port.stat[KW_I2C_FAIL_REFUSED] == 2u && pc_port.stat[KW_I2C_FAIL_LENGTH] == 1u);
    CHECK(kw_i2c_port_unbind(&pc_port) == KW_OK);
}

/* ---- sub-addresses of variable length --------------------------------------------------------------------------------
 * 가변 길이 하위 주소 */
#define VL_ADDR 0x33
static uint8_t vl_cells[16], vl_value[4], vl_new[4];
static uint32_t vl_sub;
static int vl_commands;

/* The highest 7 bits come first, and bit 7 of every byte but the last is 1. No sub_len says that: the unit has no SUB,
 * and the function takes it as PARA.
 * 상위 7비트부터 보내고 마지막을 제외한 모든 바이트의 비트 7은 1이다. sub_len으로 표현할 수 없어 유닛에 SUB를 두지 않고 함수가
 * PARA로 받는다. */
static int vl_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    const uint8_t *para = kw_i2c_frame_para(f);
    uint32_t i;

    switch (ev) {
    case KW_I2C_AT_PARA:
        if (para[f->p - 1u] & 0x80u) {
            if (f->p == 4u)
                return KW_I2C_T_NACK;                       /* no end in sight / 끝이 보이지 않는다. */
            kw_i2c_frame_set(f, f->p + 1u, 0u);
            return KW_I2C_T_ACK;
        }
        for (i = 0, vl_sub = 0; i < f->p; i++)
            vl_sub = vl_sub << 7 | (para[i] & 0x7Fu);
        if (vl_sub < sizeof vl_cells) {
            kw_i2c_frame_set(f, f->p, sizeof vl_cells - vl_sub);
            kw_i2c_frame_recv(f, vl_cells + vl_sub, sizeof vl_cells - vl_sub);
        } else if (vl_sub == 0x12345u) {
            kw_i2c_frame_set(f, f->p, sizeof vl_new);
            kw_i2c_frame_recv(f, vl_new, sizeof vl_new);
        } else if (vl_sub == 0x100u) {
            add(&vl_commands);
        } else {
            return KW_I2C_T_NACK;
        }
        return KW_I2C_T_ACK;
    case KW_I2C_AT_DATA:
        if (vl_sub == 0x12345u)
            memcpy(vl_value, vl_new, sizeof vl_value);
        return KW_I2C_T_ACK;
    default:                                                /* KW_I2C_AT_READ / KW_I2C_AT_READ 시점 */
        if (vl_sub < sizeof vl_cells)
            kw_i2c_frame_send(f, vl_cells + vl_sub, sizeof vl_cells - vl_sub);
        else if (vl_sub == 0x12345u)
            kw_i2c_frame_send(f, vl_value, sizeof vl_value);
        else
            return KW_I2C_T_NACK;
        return KW_I2C_T_ACK;
    }
}
static const struct kw_i2c_cmd vl_cmd = { .flags = KW_I2C_C_RW | KW_I2C_C_VAR, .para = 1,
                                          .at = KW_I2C_AT_PARA | KW_I2C_AT_DATA | KW_I2C_AT_READ, .fn = vl_fn };
static const struct kw_i2c_unit vl_unit = { .any = &vl_cmd, .sub_len = 0 };

static void test_variable_length(void)
{
    static struct kw_i2c_port port;
    static struct kw_i2c_use use;
    uint8_t b[4], room[6];

    CHECK(kw_i2c_port_bind(&port, BUS, &(struct kw_i2c_target){ .addr = VL_ADDR }, room, sizeof room) == KW_OK);
    CHECK(kw_i2c_port_attach(&port, &use, &vl_unit, NULL, 0) == KW_OK);
    CHECK(put(VL_ADDR, (const uint8_t *)"\x03\x11\x22", 3) == 3);                              /* 1 byte / 1바이트 */
    other_stop();
    CHECK(vl_cells[3] == 0x11 && vl_cells[4] == 0x22);
    CHECK(put(VL_ADDR, (const uint8_t *)"\x82\x00", 2) == 2 && get(&vl_commands) == 1);        /* 2 bytes / 2바이트 */
    other_stop();
    CHECK(put(VL_ADDR, (const uint8_t *)"\x84\xC6\x45\x01\x02\x03\x04", 7) == 7);              /* 3 bytes / 3바이트 */
    other_stop();
    CHECK(memcmp(vl_value, "\x01\x02\x03\x04", 4) == 0);
    CHECK(put(VL_ADDR, (const uint8_t *)"\x84\xC6\x45", 3) == 3 && take(VL_ADDR, b, 4) == 1 && b[0] == 1 && b[3] == 4);
    CHECK(put(VL_ADDR, (const uint8_t *)"\x80\x80\x80\x80", 4) == 3);                          /* no end in sight
         * 끝이 보이지 않는다. */
    other_stop();
    CHECK(put(VL_ADDR, (const uint8_t *)"\x81", 1) == 1);                                      /* half of one / 하나의 절반 */
    other_stop();
    CHECK(port.stat[KW_I2C_FAIL_LENGTH] == 1u && port.stat[KW_I2C_FAIL_REFUSED] == 1u);
    CHECK(put(VL_ADDR, (const uint8_t *)"\x20", 1) == 0 && port.stat[KW_I2C_FAIL_REFUSED] == 2u);
    other_stop();
    CHECK(kw_i2c_port_unbind(&port) == KW_OK);
}

/* ---- answers against everything that ends a hold ---------------------------------------------------------------------
 * 클록 유지를 끝내는 모든 조건과 응답의 경합 */
#define RACE_ADDR 0x44
#define RINGS 16u
struct ask { uint32_t token, seq, read; };
static kw_msgq_t race_q;
static struct ask race_mem[8];
static uint8_t race_buf[RINGS][3];
static int race_live, race_open, race_bad, race_seq, race_end, race_ok, race_late, race_gone, race_in;

static void race_byte(uint32_t seq, uint32_t k, uint8_t *b) { *b = (uint8_t)(seq * 7u + k * 85u); }

/* Every START and every byte is a question to a thread. No call after unregister; START and END in pairs.
 * START와 각 바이트마다 스레드에 묻는다. 등록 해제 뒤에는 호출하지 않는다. START와 END는 짝을 이룬다. */
static int race_question(uint32_t event, struct kw_i2c_txn *x)
{
    struct ask q = { .token = x->token, .read = x->flags & KW_I2C_TF_READ };

    if (!get(&race_live))
        add(&race_bad);
    if (event == KW_I2C_TEV_END) {
        if (!get(&race_open))
            add(&race_bad);
        set(&race_open, 0);
        return KW_I2C_T_ACK;
    }
    if (event == KW_I2C_TEV_TX)
        return KW_I2C_T_NACK;
    if (get(&race_open) != (event == KW_I2C_TEV_RX))
        add(&race_bad);
    q.seq = (uint32_t)get(&race_seq) + 1u;
    set(&race_seq, (int)q.seq);
    if (kw_msgq_send(&race_q, &q, KW_NO_WAIT) != KW_OK)
        return KW_I2C_T_NACK;                               /* a refused START has no END / 거부된 START에는 END가 없다. */
    set(&race_open, 1);
    return KW_I2C_T_HOLD;
}
static int race_event(void *arg, uint32_t event, struct kw_i2c_txn *x)
{
    int i, r;

    (void)arg;
    set(&race_in, 1);
    for (i = 0; i < 5000; i++)                              /* some time, so that an unregister on another core meets it
                                                             * 다른 코어의 등록 해제와 겹칠 수 있게 잠시 시간을 둔다. */
        (void)get(&race_live);
    r = race_question(event, x);
    set(&race_in, 0);
    return r;
}
static const struct kw_i2c_target race_target = { .fn = race_event, .addr = RACE_ADDR, .hold_ms = 2 };

static void race_answers(void *arg)
{
    uint32_t s = (uint32_t)(uintptr_t)arg, k;
    struct ask q;
    int r;

    for (;;) {
        if (kw_msgq_recv(&race_q, &q, 20) != KW_OK) {
            if (get(&race_end))
                break;
            continue;
        }
        s = s * 1103515245u + 12345u;
        if (s >> 16 & 3u)                                   /* at once, or around the limit of the hold
                                                             * 즉시 또는 클록 유지 한도 근처 */
            (void)kw_thread_sleep(s >> 18 & 3u);
        for (k = 0; k < 3u; k++)
            race_byte(q.seq, k, &race_buf[q.seq % RINGS][k]);
        r = kw_i2c_target_reply(BUS, q.token, KW_I2C_T_ACK, q.read ? race_buf[q.seq % RINGS] : NULL, 3);
        add(r == KW_OK ? &race_ok : &race_late);
        if (kw_i2c_target_reply(BUS, q.token, KW_I2C_T_ACK, NULL, 0) != KW_ENOENT)
            add(&race_bad);                                 /* once only / 한 번만 */
    }
    (void)kw_sem_give(&done);
}

static void race_comes_and_goes(void *arg)
{
    uint32_t i = 0;

    (void)arg;
    while (!get(&race_end)) {
        set(&race_live, 1);
        if (kw_i2c_target_register(BUS, &race_target) != KW_OK)
            add(&race_bad);
        (void)kw_thread_sleep(5u + i++ % 13u);
        if (kw_i2c_target_unregister(BUS, &race_target) != KW_OK)
            add(&race_bad);
        if (get(&race_in))
            add(&race_bad);
        set(&race_live, 0);                                 /* from here on nobody calls the handler or reads a buffer
                                                             * 여기서부터 아무도 핸들러를 호출하거나 버퍼를 읽지 않는다. */
        set(&race_open, 0);
        add(&race_gone);
        (void)kw_thread_sleep(i % 2u);
    }
    (void)kw_sem_give(&done);
}

static void test_races(void)
{
    int i, k, n, wrong = 0, taken = 0, broken = 0;
    uint8_t b[4], want;
    uint32_t seq;

    kw_msgq_init(&race_q, race_mem, sizeof race_mem[0], 8);
    spawn("answer0", race_answers, (void *)11, 7, KW_CORE(0));
    spawn("answer1", race_answers, (void *)77, 7, KW_CORE(NCORES - 1));
    spawn("comes", race_comes_and_goes, NULL, 8, KW_CORE(NCORES / 2));
    for (i = 0; i < 3000; i++) {
        switch (rnd() % 4u) {
        case 0:                                             /* a write whose bytes are judged by a thread
                                                             * 스레드가 바이트를 판정하는 쓰기 */
            n = put(RACE_ADDR, (const uint8_t *)"abc", 1 + (int)(rnd() % 3u));
            taken += n > 0;
            other_stop();
            break;
        case 1:                                             /* broken off while a thread is asked / 스레드에 묻는 중에 끊겼다. */
            other_begin(XI2C_EXT_START, RACE_ADDR << 1 | 1u);
            (void)kw_thread_sleep(rnd() % 3u);
            other_begin(XI2C_EXT_ERROR, 0);
            (void)other_wait();
            broken++;
            break;
        default:
            if (other_start(RACE_ADDR, 1) == 1) {
                seq = (uint32_t)get(&race_seq);             /* nobody else asks / 다른 쪽에서는 묻지 않는다. */
                n = 1 + (int)(rnd() % 3u);
                for (k = 0; k < n; k++) {
                    b[k] = (uint8_t)other_read(k != n - 1);
                    race_byte(seq, (uint32_t)k, &want);
                    wrong += b[k] != want && b[k] != 0xFFu; /* 0xFF: unregistered meanwhile
                                                             * 0xFF이면 그사이 등록이 해제되었다. */
                }
                taken++;
            }
            other_stop();
            break;
        }
    }
    set(&race_end, 1);
    wait_done(3);
    printf("races: %d exchanges taken, %d broken, %d answers, %d too late, %d times unregistered\n", taken, broken, race_ok,
           race_late, race_gone);
    CHECK(wrong == 0 && race_bad == 0 && taken > 200 && race_ok > 200 && race_late > 50 && race_gone > 50);
    CHECK(i2c0_data()->held == 0u && !kw_i2c_target_active(&i2c0_data()->bus) && BUS->state->refs == 0u);
}

/* ---- a value that a function changes in several steps ----------------------------------------------------------------
 * 함수가 여러 단계로 바꾸는 값 */
static uint32_t slow_mem[16];
static int slow_calls, slow_half, slow_end;
static int slow_fill(struct kw_i2c_frame *f, uint32_t ev)
{
    uint32_t i, v = ~slow_mem[0];
    int k;

    (void)f; (void)ev;
    for (i = 0; i < 16u; i++) {
        __atomic_store_n(&slow_mem[i], v, __ATOMIC_SEQ_CST);
        for (k = 0; k < 500; k++)
            (void)get(&slow_end);
    }
    add(&slow_calls);
    return KW_I2C_T_ACK;
}
static const struct kw_i2c_cmd slow_cmds[] = { { .sub = 1, .flags = KW_I2C_C_W, .at = KW_I2C_AT_SUB, .fn = slow_fill } };
static const struct kw_i2c_unit slow_unit = { .cmds = slow_cmds, .n = 1, .sub_len = 1 };

static void slow_reader(void *arg)
{
    uint32_t v[16], i;

    (void)arg;
    while (!get(&slow_end)) {
        for (i = 0; i < 5000u; i++) {
            kw_i2c_val_get(v, slow_mem, sizeof v);
            if (v[0] != v[15] || v[0] != v[7])
                add(&slow_half);
        }
        (void)kw_thread_sleep(1);
    }
    (void)kw_sem_give(&done);
}

static void test_one_piece(void)
{
    static struct kw_i2c_port port;
    static struct kw_i2c_use use;
    uint8_t room[2];
    int i;

    CHECK(kw_i2c_port_bind(&port, BUS, &(struct kw_i2c_target){ .addr = 0x15 }, room, sizeof room) == KW_OK);
    CHECK(kw_i2c_port_attach(&port, &use, &slow_unit, NULL, 0) == KW_OK);
    spawn("reader0", slow_reader, NULL, 14, KW_CORE(0));         /* the handler is on one of the cores
         * 핸들러는 코어 중 하나에서 실행된다. */
    spawn("reader1", slow_reader, NULL, 14, KW_CORE(NCORES - 1));
    for (i = 0; i < 300; i++) {
        CHECK(put(0x15, (const uint8_t *)"\x01", 1) == 1);
        other_stop();
    }
    set(&slow_end, 1);
    wait_done(2);
    CHECK(slow_calls == 300 && slow_half == 0 && kw_i2c_port_unbind(&port) == KW_OK);
}

/* ---- a unit that goes while a thread gives the frame its next room ---------------------------------------------------
 * 스레드가 프레임에 다음 공간을 주는 동안 유닛이 사라지는 경우 */
#define DP_ADDR 0x17
static struct kw_i2c_port dp_port;
static struct kw_i2c_use dp_use;
static uint8_t dp_page[4], dp_room[4];
static kw_msgq_t dp_q;
static uint32_t dp_mem[4];
static int dp_bad, dp_end, dp_answered, dp_late, dp_gone;

static int dp_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    if (ev == KW_I2C_AT_PARA) {
        kw_i2c_frame_recv(f, dp_page, sizeof dp_page);
        return KW_I2C_T_ACK;
    }
    return kw_msgq_send(&dp_q, &f->token, KW_NO_WAIT) == KW_OK ? KW_I2C_T_HOLD : KW_I2C_T_NACK;
}
static const struct kw_i2c_cmd dp_cmds[] = {
    { .sub = 7, .flags = KW_I2C_C_W | KW_I2C_C_VAR, .data = 100, .at = KW_I2C_AT_PARA | KW_I2C_AT_DATA, .fn = dp_fn },
};
static const struct kw_i2c_unit dp_unit = { .cmds = dp_cmds, .n = 1, .sub_len = 1 };

static void dp_answers(void *arg)
{
    uint32_t token;

    (void)arg;
    for (;;) {
        if (kw_msgq_recv(&dp_q, &token, 20) != KW_OK) {
            if (get(&dp_end))
                break;
            continue;
        }
        kw_i2c_frame_recv(&dp_port.f, dp_page, sizeof dp_page);
        add(kw_i2c_frame_reply(&dp_port, token, KW_I2C_T_ACK) == KW_OK ? &dp_answered : &dp_late);
    }
    (void)kw_sem_give(&done);
}

static void dp_comes_and_goes(void *arg)
{
    uint32_t i, k;

    (void)arg;
    for (i = 0; !get(&dp_end); i++) {
        if (kw_i2c_port_attach(&dp_port, &dp_use, &dp_unit, NULL, 0) != KW_OK)
            add(&dp_bad);
        (void)kw_thread_sleep(5u + i * 7u % 29u);
        for (k = 0; k < i % 97u * 20u; k++)                 /* anywhere between two ticks / 두 틱 사이의 임의 시점 */
            (void)get(&dp_end);
        if (kw_i2c_port_detach(&dp_port, &dp_use) != KW_OK)
            add(&dp_bad);
        memset(dp_page, 0xEE, sizeof dp_page);              /* the page is ours again / 페이지가 다시 우리 소유가 되었다. */
        (void)kw_thread_sleep(1);
        for (k = 0; k < sizeof dp_page; k++)
            if (__atomic_load_n(&dp_page[k], __ATOMIC_SEQ_CST) != 0xEE)
                add(&dp_bad);
        add(&dp_gone);
    }
    (void)kw_sem_give(&done);
}

static void test_detach_races(void)
{
    int i, bytes = 0;

    kw_msgq_init(&dp_q, dp_mem, sizeof dp_mem[0], 4);
    CHECK(kw_i2c_port_bind(&dp_port, BUS, &(struct kw_i2c_target){ .addr = DP_ADDR }, dp_room, sizeof dp_room) == KW_OK);
    spawn("dp_answer", dp_answers, NULL, 7, KW_CORE(0));
    spawn("dp_comes", dp_comes_and_goes, NULL, 8, KW_CORE(NCORES - 1));
    for (i = 0; i < 1500; i++) {
        bytes += put(DP_ADDR, (const uint8_t *)"\x07" "abcdefghijklmnop", 17) > 0;
        other_stop();
    }
    set(&dp_end, 1);
    wait_done(2);
    printf("a unit that goes: %d frames taken, %d answers, %d too late, %d times gone\n", bytes, dp_answered, dp_late, dp_gone);
    CHECK(dp_bad == 0 && bytes > 100 && dp_answered > 100 && dp_gone > 50);
    CHECK(kw_i2c_port_unbind(&dp_port) == KW_OK);
}

/* ---- a port that is bound again while a thread is late with an answer to the time before -----------------------------
 * 스레드가 이전 요청의 응답에 늦는 동안 포트가 다시 연결되는 경우 */
static int again_end;
static void again_late(void *arg)
{
    (void)arg;
    while (!get(&again_end))
        for (int i = 0; i < 200; i++) {
            kw_i2c_frame_send(&pc_port.f, "ab", 2);
            if (kw_i2c_frame_reply(&pc_port, 0xFFFFFFF0u, KW_I2C_T_ACK) != KW_ENOENT || kw_i2c_port_held(&pc_port) != 0u)
                add(&race_bad);
        }
    (void)kw_sem_give(&done);
}

static void test_bind_again(void)
{
    int i;

    spawn("late", again_late, NULL, 14, KW_CORE(NCORES - 1));
    for (i = 0; i < 2000; i++) {
        CHECK(pc_start() == KW_OK && kw_i2c_port_unbind(&pc_port) == KW_OK);
        if (i % 50 == 0)
            (void)kw_thread_sleep(1);
    }
    set(&again_end, 1);
    wait_done(1);
    CHECK(race_bad == 0);
    if (kw_sim_violations != 0u || kw_drv_irq_missed != 0u || kw_irq_spurious != 0u)
        printf("missed %u, spurious %u; violation: %s\n", (unsigned)kw_drv_irq_missed, (unsigned)kw_irq_spurious,
               kw_sim_last_violation());
    CHECK(kw_sim_violations == 0u && kw_irq_spurious == 0u && kw_drv_irq_missed == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_eeprom)
    KW_TEST(test_process_call)
    KW_TEST(test_variable_length)
    KW_TEST(test_races)
    KW_TEST(test_one_piece)
    KW_TEST(test_detach_races)
    KW_TEST(test_bind_again)
KW_TESTS_END
