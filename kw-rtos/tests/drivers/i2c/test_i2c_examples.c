/* The examples of samples/i2c_target on the real kernel, with one, two and four simulated cores: threads that are woken, stopped and
 * asked, handlers on another core, lines that come and go while the other controller talks. */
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

/* The module loader: every caller of this test is firmware. */
const void *kw_mod_base(const void *addr);
const void *kw_mod_base(const void *addr) { (void)addr; return NULL; }

void kw_test_boot(void)
{
    kw_sim_bus_reset();
    world_power_on();
}

/* Whole exchanges of the other controller. put(): number of bytes acknowledged. */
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
    CHECK(e1_start(BUS) == KW_OK && e2_start(BUS) == KW_OK && e3_start(BUS) == KW_OK);
    CHECK(e5_start(BUS) == KW_ENOMEM);                      /* four own addresses, no more */
}

static void test_register_map(void)
{
    uint8_t b[8];

    CHECK(get_at(0x48, "\x00", 1, b, 2) == 2 && b[0] == 0xA5 && b[1] == 0u);
    CHECK(put(0x48, "\x01\x5A", 2) == 2 && e1_ctrl == 0x5A);
    UNTIL(seen.ctrl == 1u);                                 /* a notification has woken the thread */
    CHECK(put(0x49, "\x11\x78\x56\x34\x12", 5) == 5 && e1_limit[1] == 0x12345678u);
    UNTIL(seen.limits == 1u);                               /* a semaphore */
    CHECK(get_at(0x48, "\x11", 1, b, 4) == 4 && b[0] == 0x78 && b[3] == 0x12);      /* the same map on both addresses */
    e1_set_status(0xBEEF);
    CHECK(get_at(0x49, "\x02", 1, b, 2) == 2 && b[0] == 0xEF && b[1] == 0xBE);
    CHECK(put(0x48, "\x00\x01", 2) == 1 && e1_a.stat[KW_I2C_FAIL_ACCESS] == 1u);    /* the identity is read-only */
    CHECK(put(0x48, "\x33", 1) == 0 && e1_a.stat[KW_I2C_FAIL_UNKNOWN] == 1u);
}

static void test_buffer(void)
{
    uint8_t b[64];
    int i;

    b[0] = 0x0F;
    b[1] = 0x80;
    for (i = 2; i < 64; i++)
        b[i] = (uint8_t)(i * 5);
    CHECK(put(0x50, b, 64) == 64 && memcmp(e2_buf + 0xF80, b + 2, 62) == 0);
    UNTIL(seen.buffers != 0u);
    (void)kw_thread_sleep(5);
    CHECK(seen.buffers == 1u);                              /* one event for 62 bytes */
    memset(b, 0, sizeof b);
    CHECK(get_at(0x50, "\x0F\x82", 2, b, 3) == 3 && b[0] == (uint8_t)(4 * 5) && b[2] == (uint8_t)(6 * 5));
}

static int frame(uint8_t cmd, const uint8_t *data, int n)       /* [command][count][data][sum] */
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
    CHECK(seen.work == work);                               /* suspended since examples_init() */
    CHECK(frame(0x10, (const uint8_t *)"\x2C\x01", 2) && e3_speed == 300u);
    UNTIL(seen.work > work + 3u);                                  /* the frame has started it */
    CHECK(frame(0x11, NULL, 0));
    (void)kw_thread_sleep(3);
    work = seen.work;
    (void)kw_thread_sleep(10);
    CHECK(seen.work == work);                               /* and this one has stopped it */
    CHECK(!frame(0x10, (const uint8_t *)"\x01", 1) && e3_port.stat[KW_I2C_FAIL_REFUSED] == 1u && seen.work == work);
    CHECK(put(0x60, "\x11\x00\x00", 3) == 2 && e3_port.stat[KW_I2C_FAIL_CHECK] == 1u);

    CHECK(frame(0x12, (const uint8_t *)"\x01\x02\x03", 3) && frame(0x12, (const uint8_t *)"\x0A", 1));
    UNTIL(seen.jobs == 2u);
    CHECK(seen.job_sum == 16u);

    /* the emergency acts at its byte: STOP has not come yet */
    CHECK(frame(0x10, (const uint8_t *)"\x01\x00", 2) && e4_outputs == 1u);
    UNTIL(seen.work > work);
    CHECK(other_start(0x60, 0) == 1 && other_write(0xE0) == 1 && e4_outputs == 0u && seen.emergencies == 1u);
    (void)kw_thread_sleep(3);
    work = seen.work;
    (void)kw_thread_sleep(10);
    CHECK(seen.work == work);
    other_stop();
    CHECK(seen.emergencies == 1u);
}

/* ---- a line for a while ------------------------------------------------------------------------------------------- */
static int answer;
static void waiter(void *arg)
{
    set(&answer, e6_wait((uint32_t)(uintptr_t)arg));
    (void)kw_sem_give(&done);
}

static void test_line_for_a_while(void)
{
    set(&answer, -100);
    CHECK(put(0x48, "\x80\x31", 2) == 0);                   /* nobody knows the sub-address */
    spawn("waiter", waiter, (void *)5000, 9, KW_CORE(NCORES - 1));
    UNTIL(e1_map.d->dyn != NULL);
    CHECK(put(0x48, "\x80\x31", 2) == 2);
    wait_done(1);
    CHECK(get(&answer) == 0x31 && e1_map.d->dyn == NULL && put(0x48, "\x80\x31", 2) == 0);
    spawn("waiter2", waiter, (void *)10, 9, KW_CORE(NCORES - 1));
    wait_done(1);
    CHECK(get(&answer) == KW_ETIMEOUT && e1_map.d->dyn == NULL);
}

/* Lines come and go on one core while the other controller writes to them from another: the byte is either refused or arrives. */
static int stop, came, wrong_byte;
static void coming_and_going(void *arg)
{
    int i, r;

    (void)arg;
    for (i = 0; i < 200; i++) {
        r = e6_wait(1u + (uint32_t)i % 23u);
        came += r >= 0;
        wrong_byte += r >= 0 && r != 0x77;
    }
    set(&stop, 1);
    (void)kw_sem_give(&done);
}

static void test_lines_under_load(void)
{
    int n, taken = 0, other_values = 0;
    uint8_t b[2];

    spawn("coming", coming_and_going, NULL, 9, KW_CORE(NCORES - 1));
    while (!get(&stop)) {
        n = put(0x48, "\x80\x77", 2);
        CHECK(n == 0 || n == 1 || n == 2);
        taken += n == 2;
        other_values += get_at(0x49, "\x02", 1, b, 2) != 2 || b[0] != 0xEF || b[1] != 0xBE;
    }
    wait_done(1);
    printf("lines that came and went: %d bytes taken, %d arrived\n", taken, came);
    CHECK(wrong_byte == 0 && came <= taken && came > 0 && other_values == 0);
}

/* ---- answers made by a thread ----------------------------------------------------------------------------------------- */
static void test_answers(void)
{
    uint32_t i, k;
    uint8_t b[16];

    e1_stop();
    e2_stop();
    CHECK(e5_start(BUS) == KW_OK && e7_start(BUS) == KW_OK);
    for (i = 0; i < 6u; i++) {
        b[0] = (uint8_t)(0x40u + i);
        CHECK(get_at(0x61, b, 1, b, 16) == 16);
        for (k = 0; k < 16u; k++)
            CHECK(b[k] == (i << 4 | k));
    }
    CHECK(seen.measured == 6u && seen.late == 0u);
    /* channel 7 takes too long: refused when the time is up. The next question comes before that answer is ready, waits its
     * turn, and gets its own data. */
    CHECK(get_at(0x61, "\x47", 1, b, 1) == 0);
    CHECK(get_at(0x61, "\x42", 1, b, 2) == 2 && b[0] == 0x20 && b[1] == 0x21);
    UNTIL(seen.late == 1u);
    CHECK(seen.measured == 7u && e5_port.stat[KW_I2C_FAIL_ABORT] == 1u);
}

static void test_raw_stream(void)
{
    uint8_t b[70];
    int i;

    memset(b, 0x10, sizeof b);
    CHECK(put(0x62, "abc", 3) == 3 && seen.bytes == 3u && seen.frames == 1u);
    CHECK(other_start(0x62, 1) == 1 && other_read(1) == 'a' && other_read(1) == 'b' && other_read(0) == 'c');
    other_stop();
    CHECK(other_start(0x62, 1) == 0);                       /* nothing there: the address is refused */
    other_stop();
    CHECK(put(0x62, b, 70) == 64 && seen.lost == 1u);       /* full: the other controller sees it */
    for (i = 0; i < 64; i++)
        b[i] = 0;
    CHECK(other_start(0x62, 1) == 1);
    for (i = 0; i < 64; i++)
        b[i] = (uint8_t)other_read(i != 63);
    other_stop();
    CHECK(b[0] == 0x10 && b[63] == 0x10);
}

/* ---- a random controller against threads on every core -------------------------------------------------------------------- */
#define CELLS 64u
static uint8_t cells[CELLS];
static uint32_t pairs[8];                                   /* both halves of a value are always equal */
static kw_msgq_t rq;
static uint32_t rq_mem[4][(sizeof(struct kw_i2c_rec) + 4u + 7u) / 8u * 2u];
static const struct kw_i2c_line rlines[] = {
    { .sub = 0x00, .span = CELLS - 1u, .len = 1, .flags = KW_I2C_L_RW, .mem = cells },
    { .sub = 0x40, .span = 7, .len = 4, .flags = KW_I2C_L_RW, .mem = pairs },
    { .sub = 0x50, .len = 4, .flags = KW_I2C_L_W, .fn = kw_i2c_act_msgq, .obj = &rq },
    { .sub = 0x60, .len = 4, .flags = KW_I2C_L_R | KW_I2C_L_HOLD, .fn = kw_i2c_act_msgq, .obj = &rq },
};
KW_I2C_MAP_DEFINE(rmap, rlines, 1, 0);
static struct kw_i2c_port rport;
static uint8_t rstage[4];
static int jobs_seen, job_errors, half, ending;

static void server(void *arg)                               /* takes the values and makes the answers, in order */
{
    union { struct kw_i2c_rec rec; uint32_t room[8]; } m;
    const uint8_t *data = (const uint8_t *)&m + offsetof(struct kw_i2c_rec, data);
    uint32_t v;

    (void)arg;
    for (;;) {
        if (kw_msgq_recv(&rq, &m, 20) != KW_OK) {
            if (get(&ending))
                break;
            continue;
        }
        if (m.rec.op == KW_I2C_OP_WRITE) {
            memcpy(&v, data, 4);
            job_errors += v != (uint32_t)jobs_seen;         /* none lost, doubled or out of order */
            jobs_seen++;
        } else {
            v = 0xA0000000u | (uint32_t)jobs_seen;
            (void)kw_i2c_map_reply(&rport, m.rec.token, KW_OK, &v, 4);
        }
    }
    (void)kw_sem_give(&done);
}

static void copier(void *arg)                               /* reads and writes values against the handler */
{
    uint32_t v, i = 0;

    (void)arg;
    while (!get(&ending)) {
        kw_i2c_map_get(&rmap, &v, &pairs[i % 8u], 4);
        if ((v >> 16) != (v & 0xFFFFu))
            __atomic_add_fetch(&half, 1, __ATOMIC_SEQ_CST);
        v = i << 16 | (i & 0xFFFFu);
        kw_i2c_map_set(&rmap, &pairs[(i + 3u) % 8u], &v, 4);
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

    e5_stop();
    e7_stop();
    kw_msgq_init(&rq, rq_mem, sizeof rq_mem[0], 4);
    memset(shadow, 0, sizeof shadow);
    CHECK(kw_i2c_map_bind(&rport, &rmap, BUS, 0x70, rstage, sizeof rstage) == KW_OK);
    spawn("server", server, NULL, 7, KW_AFFINITY_ANY);
    spawn("copier0", copier, NULL, 12, KW_CORE(0));
    spawn("copier1", copier, NULL, 12, KW_CORE(NCORES - 1));
    for (i = 0; i < 1500u; i++) {
        switch (rnd() % 5u) {
        case 0:                                             /* bytes in */
            at = rnd() % (CELLS - 6u);
            n = 1u + rnd() % 6u;
            b[0] = (uint8_t)at;
            for (k = 0; k < n; k++)
                shadow[at + k] = b[1u + k] = (uint8_t)rnd();
            CHECK(put(0x70, b, (int)n + 1) == (int)n + 1);
            break;
        case 1:                                             /* bytes out */
            at = rnd() % (CELLS - 6u);
            b[0] = (uint8_t)at;
            CHECK(get_at(0x70, b, 1, b, 6) == 6 && memcmp(b, shadow + at, 6) == 0);
            break;
        case 2:                                             /* a value in and out: never half of one */
            b[0] = (uint8_t)(0x40u + rnd() % 8u);
            v = rnd() & 0xFFFFu;
            v |= v << 16;
            memcpy(b + 1, &v, 4);
            CHECK(put(0x70, b, 5) == 5);
            CHECK(get_at(0x70, b, 1, b, 4) == 4 && b[0] == b[2] && b[1] == b[3]);
            break;
        case 3:                                             /* a message to a thread: refused while the queue is full */
            b[0] = 0x50;
            memcpy(b + 1, &sent, 4);
            n = (uint32_t)put(0x70, b, 5);
            CHECK(n == 5u || n == 4u);
            sent += n == 5u;
            break;
        default:                                            /* an answer of that thread, behind all messages before it */
            CHECK(get_at(0x70, "\x60", 1, b, 4) == 4);
            memcpy(&v, b, 4);
            CHECK(v == (0xA0000000u | sent));
            break;
        }
    }
    set(&ending, 1);
    wait_done(3);
    CHECK(half == 0 && job_errors == 0 && jobs_seen == (int)sent && sent > 100u);
    CHECK(kw_i2c_map_unbind(&rport) == KW_OK);
}

static void test_nothing_left(void)
{
    struct kw_i2c_tstat s;

    e3_stop();
    CHECK(BUS->state->refs == 0u && kw_i2c_target_get_stats(BUS, &s) == KW_OK && s.errors == 0u && s.hold_timeout == 1u);
    if (kw_sim_violations != 0u || kw_drv_irq_missed != 0u || kw_irq_spurious != 0u)
        printf("missed %u, spurious %u; violation: %s\n", (unsigned)kw_drv_irq_missed, (unsigned)kw_irq_spurious,
               kw_sim_last_violation());
    CHECK(kw_sim_violations == 0u && kw_irq_spurious == 0u && kw_drv_irq_missed == 0u);
}

KW_TESTS_BEGIN
    KW_TEST(test_start)
    KW_TEST(test_register_map)
    KW_TEST(test_buffer)
    KW_TEST(test_threads_controlled)
    KW_TEST(test_line_for_a_while)
    KW_TEST(test_lines_under_load)
    KW_TEST(test_answers)
    KW_TEST(test_raw_stream)
    KW_TEST(test_random)
    KW_TEST(test_nothing_left)
KW_TESTS_END
