/* The examples of samples/i2c_target on the real kernel, with one, two and four simulated cores: threads that are woken, stopped and
 * asked, handlers on another core, units that come and go while the other controller talks.
 * 시뮬레이션 코어 1개, 2개, 4개로 실제 커널에서 samples/i2c_target 예제를 실행한다. 깨우거나 멈추거나 요청을 받는 스레드, 다른
 * 코어의 핸들러, 상대 컨트롤러가 통신하는 중에 붙고 떨어지는 유닛을 시험한다. */
#include "i2c_world.h"
#include "../../../samples/i2c_target/examples.h"

void world_step(void) { (void)kw_thread_sleep(1); }

static int  get(const int *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); }
static void set(int *p, int v) { __atomic_store_n(p, v, __ATOMIC_SEQ_CST); }

#define UNTIL(cond) do { \
        uint32_t left_ = 20000; \
        while (!(cond) && left_-- != 0u) \
            (void)kw_thread_sleep(1); \
        CHECK(cond); \
    } while (0)

/* The module loader: every caller of this test is firmware.
 * 모듈 로더에서 이 테스트의 모든 호출자는 펌웨어다. */
const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }

void kw_test_boot(void)
{
    kw_sim_bus_reset();
    world_power_on();
}

/* Whole exchanges of the other controller. put(): number of bytes acknowledged.
 * 상대 컨트롤러의 전체 교환이다. put()은 ACK를 받은 바이트 수를 반환한다. */
static int put(uint32_t addr, const void *buf, int n)
{
    const uint8_t *b = buf;
    int i = 0;

    if (other_start(addr, 0) == 1)
        while (i < n && other_write(b[i]) == 1)
            i++;
    other_stop();
    return i;
}
static int get_at(uint32_t addr, const void *sub, int nsub, uint8_t *buf, int n)
{
    const uint8_t *s = sub;
    int i, ack = other_start(addr, 0);

    for (i = 0; ack == 1 && i < nsub; i++)
        ack = other_write(s[i]);
    ack = ack == 1 ? other_start(addr, 1) : 0;
    for (i = 0; ack == 1 && i < n; i++)
        buf[i] = (uint8_t)other_read(i != n - 1);
    other_stop();
    return ack == 1 ? n : 0;
}

static void test_start(void)
{
    CHECK(kw_dev_init(1) == 0 && kw_dev_is_ready(BUS));
    CHECK(examples_init(8) == KW_OK);
    CHECK(device_start(BUS) == KW_OK && buffer_start(BUS) == KW_OK && control_start(BUS) == KW_OK);
    CHECK(meter_start(BUS) == KW_ENOMEM);                   /* four own addresses, no more / 자체 주소는 최대 네 개다. */
}

/* Registers and a command for a thread: constants only.
 * 레지스터와 스레드용 명령은 상수만 쓴다. */
static void test_registers(void)
{
    uint8_t b[8];

    CHECK(get_at(0x48, "\x00", 1, b, 2) == 2 && b[0] == 0x4B && b[1] == 0x57);
    CHECK(put(0x48, "\x02\x34\x12", 3) == 3 && dev_limit == 0x1234u);
    UNTIL(seen.limits == 1u);                               /* a semaphore has woken the thread / 세마포어가 스레드를 깨웠다. */
    CHECK(put(0x48, "\x02\x35\x12\x99", 4) == 3 && dev_port.stat[KW_I2C_FAIL_LENGTH] == 1u);
    CHECK(put(0x48, "\x20\x5A", 2) == 2 && dev_ctrl == 0x5A);
    UNTIL(seen.ctrl == 1u);                                 /* a notification / 알림 */
    CHECK(put(0x48, "\x12\x01\x02\x03", 4) == 4 && get_at(0x48, "\x11", 1, b, 4) == 4);
    CHECK(b[0] == 0 && b[1] == 1 && b[2] == 2 && b[3] == 3);
    device_set_status(0xBEEF);
    CHECK(get_at(0x48, "\x04", 1, b, 2) == 2 && b[0] == 0xEF && b[1] == 0xBE);
    CHECK(put(0x48, "\x00\x55", 2) == 1 && dev_port.stat[KW_I2C_FAIL_ACCESS] == 1u);
    CHECK(put(0x48, "\x77", 1) == 0 && dev_port.stat[KW_I2C_FAIL_UNKNOWN] == 1u);
    CHECK(put(0x48, "\x30\x05\xA1\xA2\x01\x02\x03", 7) == 7);      /* LEN | PARA[2] | DATA[LEN - 2]
         * LEN | PARA[2] | DATA[LEN - 2] 형식 */
    UNTIL(seen.commands == 1u);
    CHECK(seen.command_sum == 0xA1u + 0xA2u + 6u);
    CHECK(put(0x48, "\x30\x01\xA1", 3) == 1 && put(0x48, "\x30\x23", 2) == 1 && dev_port.stat[KW_I2C_FAIL_LENGTH] == 3u);
}

static void test_vendor(void)
{
    uint8_t m[12] = "\x90\x40\x82\x11\x22\x00\x03\x07\x08\x09";

    CHECK(put(0x48, "\x5A\xC0\xDE\x12\x34", 5) == 5 && dev_unlocked == 1u);
    CHECK(put(0x48, "\x5A\xC0\xDF\x12\x34", 5) == 2 && dev_unlocked == 0u);             /* refused at the wrong byte
         * 잘못된 바이트에서 거부되었다. */
    m[10] = kw_i2c_pec(0, m, 10);
    CHECK(put(0x48, m + 1, 10) == 10 && seen.vendor == 1u && seen.vendor_op == 0x82u && seen.vendor_block == 3u);
    m[8] ^= 1u;
    CHECK(put(0x48, m + 1, 10) == 9 && seen.vendor == 1u);                                /* the CRC byte / CRC 바이트 */
    m[2] = 0x00;
    m[3] = kw_i2c_pec(0, m, 3);
    CHECK(put(0x48, m + 1, 3) == 3 && seen.vendor == 2u && seen.vendor_block == 0u);      /* no arguments, no block
         * 인수도 블록도 없다. */
    CHECK(put(0x48, "\x40\x81\x00\x30", 4) == 3);                                        /* a block that has no room
         * 들어갈 공간이 없는 블록 */
}

/* A download of n bytes in frames of up to `most`: the first byte that was refused, or -1.
 * 최대 `most`바이트인 프레임들로 n바이트를 내려받는다. 처음 거부된 바이트 또는 -1을 반환한다. */
static int download(const uint8_t *image, int n, int most)
{
    uint8_t f[80] = { 0xD0, (uint8_t)n, (uint8_t)(n >> 8), 0, 0 };
    int seq = 0, at = 0, k;

    if (put(0x48, f, 5) != 5)
        return 0;
    for (f[0] = 0xD1; at < n; at += k) {
        k = n - at < most ? n - at : most;
        f[1] = (uint8_t)seq++;
        memcpy(f + 2, image + at, (size_t)k);
        if (put(0x48, f, k + 2) != k + 2)
            return at;
    }
    return put(0x48, "\xD2", 1) == 1 ? -1 : n;
}

static void test_download(void)
{
    uint8_t image[IMAGE_MAX];
    uint32_t pages, images;
    int i, round;

    for (round = 0; round < 6; round++) {
        static const int size[6] = { 20, 256, 100, 1, 16, 255 }, most[6] = { 11, 64, 7, 5, 16, 33 };

        for (i = 0; i < size[round]; i++)
            image[i] = (uint8_t)(i * 7 + round);
        pages = seen.pages;
        images = seen.images;
        CHECK(download(image, size[round], most[round]) == -1 && seen.images == images + 1u);
        UNTIL(seen.pages == pages + (uint32_t)(size[round] + 15) / 16u);
        CHECK(memcmp(dl_image, image, (size_t)size[round]) == 0);
        (void)kw_thread_sleep(2);
    }
    images = seen.images;
    CHECK(put(0x48, "\xD0\x10\0\0\0", 5) == 5 && put(0x48, "\xD1\x05\x01\x02", 4) == 1);       /* a wrong number / 잘못된 번호 */
    CHECK(put(0x48, "\xD1\x00\x01", 3) == 1 && put(0x48, "\xD2", 1) == 1 && seen.images == images);  /* that was the end
         * 거기가 끝이었다. */
    CHECK(put(0x48, "\xD0\x01\x01\0\0", 5) == 4);                                                  /* too large / 너무 크다. */
}

static int take(uint32_t addr, uint8_t *b, int n)           /* a read alone; 0: refused / 읽기만 한다. 0이면 거부되었다. */
{
    int i, ack = other_start(addr, 1) == 1;

    for (i = 0; ack && i < n; i++)
        b[i] = (uint8_t)other_read(i != n - 1);
    other_stop();
    return ack;
}

static void test_queue(void)
{
    uint8_t b[8];
    int i;

    CHECK(take(0x0C, b, 1) == 0);                           /* nobody has called / 아무도 호출하지 않았다. */
    for (i = 0; i < 5; i++)
        device_event((uint8_t)(0xE0 + i));
    CHECK(take(0x0C, b, 1) == 1 && b[0] == 0x90 && take(0x0C, b, 1) == 0);
    CHECK(take(0x48, b, 2) == 1 && b[0] == 0xE0 && b[1] == 0xE1);
    CHECK(get_at(0x48, "\x00", 1, b, 1) == 1 && b[0] == 0x4B);     /* a register in between / 중간에 레지스터 하나 */
    CHECK(take(0x48, b, 4) == 1 && b[0] == 0xE2 && b[2] == 0xE4 && b[3] == 0x00);
    for (i = 0; i < 100; i++) {                             /* one event at a time, against the thread that brings them
                                                             * 이벤트를 보내는 스레드와 동시에 한 번에 이벤트 하나씩 처리한다. */
        device_event((uint8_t)(1 + i));
        CHECK(take(0x48, b, 1) == 1 && b[0] == 1 + i);
    }
}

static void test_buffer(void)
{
    uint8_t b[64];
    int i;

    b[0] = 0x0F;
    b[1] = 0x80;
    for (i = 2; i < 64; i++)
        b[i] = (uint8_t)(i * 5);
    CHECK(put(0x50, b, 64) == 64 && memcmp(buffer_mem + 0xF80, b + 2, 62) == 0);
    UNTIL(seen.buffers != 0u);
    (void)kw_thread_sleep(5);
    CHECK(seen.buffers == 1u);                              /* one event for 62 bytes / 62바이트에 이벤트 하나 */
    memset(b, 0, sizeof b);
    CHECK(get_at(0x50, "\x0F\x82", 2, b, 3) == 3 && b[0] == (uint8_t)(4 * 5) && b[2] == (uint8_t)(6 * 5));
    CHECK(put(0x50, "\x0F\xFE\x01\x02\x03", 5) == 4 && buffer_mem[4095] == 2);              /* its end / 해당 항목의 끝 */
}

static int frame(uint8_t cmd, const uint8_t *data, int n)       /* [command][count][data][sum]
                                                                 * [명령][개수][데이터][합계] 형식 */
{
    uint8_t f[12];
    int i, s = cmd + n;

    f[0] = cmd;
    f[1] = (uint8_t)n;
    for (i = 0; i < n; i++)
        s += f[2 + i] = data[i];
    f[2 + n] = (uint8_t)-s;
    return put(0x60, f, n + 3) == n + 3;
}

static void test_threads_controlled(void)
{
    uint32_t work;

    (void)kw_thread_sleep(5);
    work = seen.work;
    (void)kw_thread_sleep(5);
    CHECK(seen.work == work);                               /* suspended since examples_init()
                                                             * examples_init() 이후 중단된 상태다. */
    CHECK(frame(0x10, (const uint8_t *)"\x2C\x01", 2) && control_speed == 300u);
    UNTIL(seen.work > work + 3u);                           /* the frame has started it / 프레임이 시작시켰다. */
    CHECK(frame(0x11, NULL, 0));
    (void)kw_thread_sleep(3);
    work = seen.work;
    (void)kw_thread_sleep(10);
    CHECK(seen.work == work);                               /* and this one has stopped it / 이 프레임이 멈췄다. */
    CHECK(!frame(0x10, (const uint8_t *)"\x01", 1) && control_port.stat[KW_I2C_FAIL_REFUSED] == 1u && seen.work == work);
    CHECK(put(0x60, "\x11\x00\x00", 3) == 2 && put(0x60, "\x12\x09", 2) == 1 && control_port.stat[KW_I2C_FAIL_REFUSED] == 3u);

    CHECK(frame(0x12, (const uint8_t *)"\x01\x02\x03", 3) && frame(0x12, (const uint8_t *)"\x0A", 1));
    UNTIL(seen.jobs == 2u);
    CHECK(seen.job_sum == 16u);

    /* the emergency acts at its byte: STOP has not come yet
     * 긴급 처리는 해당 바이트에서 바로 작동한다. 아직 STOP은 오지 않았다. */
    CHECK(frame(0x10, (const uint8_t *)"\x01\x00", 2) && outputs == 1u);
    UNTIL(seen.work > work);
    CHECK(other_start(0x60, 0) == 1 && other_write(0xE0) == 1 && outputs == 0u && seen.emergencies == 1u);
    (void)kw_thread_sleep(3);
    work = seen.work;
    (void)kw_thread_sleep(10);
    CHECK(seen.work == work);
    other_stop();
    CHECK(seen.emergencies == 1u);
}

/* ---- a sub-address for a while -------------------------------------------------------------------------------------------
 * 하위 주소의 임시 사용 */
static int answer;
static void waiter(void *arg)
{
    set(&answer, device_wait((uint32_t)(uintptr_t)arg));
    (void)kw_sem_give(&done);
}

static void test_unit_for_a_while(void)
{
    int i, n = 0;

    set(&answer, -100);
    CHECK(put(0x48, "\x80\x31", 2) == 0);                   /* nobody knows the sub-address / 하위 주소를 아는 쪽이 없다. */
    spawn("waiter", waiter, (void *)5000, 9, KW_CORE(NCORES - 1));
    for (i = 0; i < 1000 && (n = put(0x48, "\x80\x31", 2)) == 0; i++)
        (void)kw_thread_sleep(1);
    CHECK(n == 2);
    wait_done(1);
    CHECK(get(&answer) == 0x31 && put(0x48, "\x80\x31", 2) == 0);
    spawn("waiter2", waiter, (void *)10, 9, KW_CORE(NCORES - 1));
    wait_done(1);
    CHECK(get(&answer) == KW_ETIMEOUT && put(0x48, "\x80\x31", 2) == 0);
}

/* The unit comes and goes on one core while the other controller writes to it from another: the byte is either refused or
 * arrives.
 * 한 코어에서 유닛을 연결하고 해제하는 동안 다른 코어의 상대 컨트롤러가 쓴다. 바이트는 거부되거나 도착해야 한다. */
static int stop, came, wrong_byte;
static void coming_and_going(void *arg)
{
    int i, r;

    (void)arg;
    for (i = 0; i < 200; i++) {
        r = device_wait(1u + (uint32_t)i % 23u);
        came += r >= 0;
        wrong_byte += r >= 0 && r != 0x77;
    }
    set(&stop, 1);
    (void)kw_sem_give(&done);
}

static void test_units_under_load(void)
{
    int n, taken = 0, other_values = 0;
    uint8_t b[2];

    spawn("coming", coming_and_going, NULL, 9, KW_CORE(NCORES - 1));
    while (!get(&stop)) {
        n = put(0x48, "\x80\x77", 2);
        CHECK(n == 0 || n == 1 || n == 2);
        taken += n == 2;
        other_values += get_at(0x48, "\x04", 1, b, 2) != 2 || b[0] != 0xEF || b[1] != 0xBE;
    }
    wait_done(1);
    printf("units that came and went: %d bytes taken, %d arrived\n", taken, came);
    CHECK(wrong_byte == 0 && came <= taken && came > 0 && other_values == 0);
}

/* ---- answers made by a thread -----------------------------------------------------------------------------------------
 * 스레드가 만드는 응답 */
static void test_answers(void)
{
    uint32_t i, k;
    uint8_t b[16];

    device_stop();
    buffer_stop();
    CHECK(meter_start(BUS) == KW_OK && stream_start(BUS) == KW_OK);
    for (i = 0; i < 6u; i++) {
        b[0] = (uint8_t)(0x40u + i);
        CHECK(get_at(0x61, b, 1, b, 16) == 16);
        for (k = 0; k < 16u; k++)
            CHECK(b[k] == (i << 4 | k));
    }
    CHECK(seen.measured == 6u && seen.late == 0u);
    /* channel 7 takes too long: refused when the time is up. The next question comes before that answer is ready, waits its
     * turn, and gets its own data.
     * 채널 7은 너무 오래 걸려 제한 시간이 지나면 거부된다. 그 응답이 준비되기 전에 다음 요청이 오고 차례를 기다려 자기
     * 데이터를 받는다. */
    CHECK(get_at(0x61, "\x47", 1, b, 1) == 0);
    CHECK(get_at(0x61, "\x42", 1, b, 2) == 2 && b[0] == 0x20 && b[1] == 0x21);
    UNTIL(seen.late == 1u);
    CHECK(seen.measured == 7u && meter_port.stat[KW_I2C_FAIL_ABORT] == 1u);
}

static void test_raw_stream(void)
{
    uint8_t b[70];
    int i;

    memset(b, 0x10, sizeof b);
    CHECK(put(0x62, "abc", 3) == 3 && seen.bytes == 3u && seen.frames == 1u);
    CHECK(other_start(0x62, 1) == 1 && other_read(1) == 'a' && other_read(1) == 'b' && other_read(0) == 'c');
    other_stop();
    CHECK(other_start(0x62, 1) == 0);                       /* nothing there: the address is refused
                                                             * 아무것도 없어 주소가 거부된다. */
    other_stop();
    CHECK(put(0x62, b, 70) == 64 && seen.lost == 1u);       /* full: the other controller sees it
                                                             * 가득 차면 다른 컨트롤러도 이를 알 수 있다. */
    for (i = 0; i < 64; i++)
        b[i] = 0;
    CHECK(other_start(0x62, 1) == 1);
    for (i = 0; i < 64; i++)
        b[i] = (uint8_t)other_read(i != 63);
    other_stop();
    CHECK(b[0] == 0x10 && b[63] == 0x10);
}

/* ---- a random controller against threads on every core --------------------------------------------------------------------
 * 모든 코어의 스레드와 무작위 컨트롤러의 경합 */
#define CELLS 64u
static uint8_t cells[CELLS];
static uint32_t pairs[8];                                   /* both halves of a value are always equal
                                                             * 한 값의 양쪽 절반은 항상 같다. */
static kw_msgq_t rq;
static uint32_t rq_mem[4][(sizeof(struct kw_i2c_rec) + 4u + 7u) / 8u * 2u];
static const struct kw_i2c_cmd rcmds[] = {
    { .sub = 0x00, .span = CELLS - 1u, .flags = KW_I2C_C_RW | KW_I2C_C_RUN, .mem = cells },
    { .sub = 0x40, .span = 7, .flags = KW_I2C_C_RW, .data = 4, .mem = pairs },
    { .sub = 0x50, .flags = KW_I2C_C_W, .data = 4, .at = KW_I2C_AT_DATA, .fn = kw_i2c_do_msgq, .obj = &rq },
    { .sub = 0x60, .flags = KW_I2C_C_R | KW_I2C_C_HOLD, .at = KW_I2C_AT_READ, .fn = kw_i2c_do_msgq, .obj = &rq },
};
static const struct kw_i2c_unit runit = { .cmds = rcmds, .n = 4, .sub_len = 1 };
static struct kw_i2c_port rport;
static struct kw_i2c_use ruse;
static uint8_t rroom[70];
static int jobs_seen, job_errors, half, ending;

static void server(void *arg)                               /* takes the values and makes the answers, in order
                                                             * 값을 받아 순서대로 응답을 만든다. */
{
    union { struct kw_i2c_rec rec; uint32_t room[8]; } m;
    const uint8_t *data = (const uint8_t *)&m + offsetof(struct kw_i2c_rec, data);
    static uint32_t out;
    uint32_t v;

    (void)arg;
    for (;;) {
        if (kw_msgq_recv(&rq, &m, 20) != KW_OK) {
            if (get(&ending))
                break;
            continue;
        }
        if (m.rec.ev == KW_I2C_AT_DATA) {
            memcpy(&v, data, 4);
            job_errors += v != (uint32_t)jobs_seen;         /* none lost, doubled or out of order
                                                             * 누락, 중복, 순서 뒤바뀜이 없다. */
            jobs_seen++;
        } else {
            out = 0xA0000000u | (uint32_t)jobs_seen;
            kw_i2c_frame_send(&rport.f, &out, 4);
            (void)kw_i2c_frame_reply(&rport, m.rec.token, KW_I2C_T_ACK);
        }
    }
    (void)kw_sem_give(&done);
}

static void copier(void *arg)                               /* reads and writes values against the handler
                                                             * 핸들러와 동시에 값을 읽고 쓴다. */
{
    uint32_t v, i = 0;

    (void)arg;
    while (!get(&ending)) {
        kw_i2c_val_get(&v, &pairs[i % 8u], 4);
        if ((v >> 16) != (v & 0xFFFFu))
            __atomic_add_fetch(&half, 1, __ATOMIC_SEQ_CST);
        v = i << 16 | (i & 0xFFFFu);
        kw_i2c_val_set(&pairs[(i + 3u) % 8u], &v, 4);
        if (++i % 64u == 0u)
            (void)kw_thread_sleep(1);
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

static void test_random(void)
{
    uint8_t shadow[CELLS + 1u], b[8];
    uint32_t v, sent = 0, i, k, n, at;

    meter_stop();
    stream_stop();
    kw_msgq_init(&rq, rq_mem, sizeof rq_mem[0], 4);
    memset(shadow, 0, sizeof shadow);
    CHECK(kw_i2c_port_bind(&rport, BUS, &(struct kw_i2c_target){ .addr = 0x70 }, rroom, sizeof rroom) == KW_OK);
    CHECK(kw_i2c_port_attach(&rport, &ruse, &runit, NULL, 0) == KW_OK);
    spawn("server", server, NULL, 7, KW_AFFINITY_ANY);
    spawn("copier0", copier, NULL, 12, KW_CORE(0));
    spawn("copier1", copier, NULL, 12, KW_CORE(NCORES - 1));
    for (i = 0; i < 1500u; i++) {
        switch (rnd() % 5u) {
        case 0:                                             /* bytes in / 들어온 바이트 */
            at = rnd() % (CELLS - 6u);
            n = 1u + rnd() % 6u;
            b[0] = (uint8_t)at;
            for (k = 0; k < n; k++)
                shadow[at + k] = b[1u + k] = (uint8_t)rnd();
            CHECK(put(0x70, b, (int)n + 1) == (int)n + 1);
            break;
        case 1:                                             /* bytes out / 나간 바이트 */
            at = rnd() % (CELLS - 6u);
            b[0] = (uint8_t)at;
            CHECK(get_at(0x70, b, 1, b, 6) == 6 && memcmp(b, shadow + at, 6) == 0);
            break;
        case 2:                                             /* a value in and out: never half of one
                                                             * 값을 주고받을 때 절반만 전달되는 일은 없다. */
            b[0] = (uint8_t)(0x40u + rnd() % 8u);
            v = rnd() & 0xFFFFu;
            v |= v << 16;
            memcpy(b + 1, &v, 4);
            CHECK(put(0x70, b, 5) == 5);
            CHECK(get_at(0x70, b, 1, b, 4) == 4 && b[0] == b[2] && b[1] == b[3]);
            break;
        case 3:                                             /* a message to a thread: refused while the queue is full
                                                             * 스레드에 보낼 메시지는 큐가 가득 차면 거부된다. */
            b[0] = 0x50;
            memcpy(b + 1, &sent, 4);
            n = (uint32_t)put(0x70, b, 5);
            CHECK(n == 5u || n == 4u);
            sent += n == 5u;
            break;
        default:                                            /* an answer of that thread, behind all messages before it
                                                             * 그 스레드의 응답은 앞선 메시지를 모두 처리한 뒤에 온다. */
            CHECK(get_at(0x70, "\x60", 1, b, 4) == 4);
            memcpy(&v, b, 4);
            CHECK(v == (0xA0000000u | sent));
            break;
        }
    }
    set(&ending, 1);
    wait_done(3);
    CHECK(half == 0 && job_errors == 0 && jobs_seen == (int)sent && sent > 100u);
    CHECK(kw_i2c_port_unbind(&rport) == KW_OK);
}

static void test_nothing_left(void)
{
    struct kw_i2c_tstat s;

    control_stop();
    CHECK(BUS->state->refs == 0u && kw_i2c_target_get_stats(BUS, &s) == KW_OK && s.errors == 0u && s.hold_timeout == 1u);
    if (kw_sim_violations != 0u || kw_drv_irq_missed != 0u || kw_irq_spurious != 0u)
        printf("missed %u, spurious %u; violation: %s\n", (unsigned)kw_drv_irq_missed, (unsigned)kw_irq_spurious,
               kw_sim_last_violation());
    CHECK(kw_sim_violations == 0u && kw_irq_spurious == 0u && kw_drv_irq_missed == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_start)
    KW_TEST(test_registers)
    KW_TEST(test_vendor)
    KW_TEST(test_download)
    KW_TEST(test_queue)
    KW_TEST(test_buffer)
    KW_TEST(test_threads_controlled)
    KW_TEST(test_unit_for_a_while)
    KW_TEST(test_units_under_load)
    KW_TEST(test_answers)
    KW_TEST(test_raw_stream)
    KW_TEST(test_random)
    KW_TEST(test_nothing_left)
KW_TESTS_END
