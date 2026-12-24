/* What another I2C controller can do to this system: examples.h says what each part is. All of them are a table of constant
 * lines and, where a line needs more than memory or an event, a function.
 *
 * Three kinds of reaction, chosen line by line:
 *   in the interrupt handler      e3_run, e3_halt, e4_emergency, the handler of E7
 *   an event wakes a thread       kw_i2c_act_notify, kw_i2c_act_sem, kw_i2c_act_msgq (with the data)
 *   a thread makes the answer     KW_I2C_L_HOLD: the clock is held until kw_i2c_map_reply() */
#include "examples.h"
#include <kw/kw.h>

volatile struct examples_seen seen;

static kw_thread_t control, limiter, worker, jobber, meter;
static uint32_t stacks[5][192];
#define EV_CTRL   0x0001u               /* notification bits of the thread `control` */
#define EV_BUFFER 0x0002u

/* ---- E1: register map ---------------------------------------------------------------------------------------- */
static const uint8_t e1_id = 0xA5;
uint8_t e1_ctrl;
static uint16_t e1_status;
uint32_t e1_limit[4];
static kw_sem_t limit_sem;
static const struct kw_i2c_line e1_lines[] = {
    { .sub = 0x00, .len = 1, .flags = KW_I2C_L_R,  .mem = (void *)(uintptr_t)&e1_id },
    { .sub = 0x01, .len = 1, .flags = KW_I2C_L_RW, .mem = &e1_ctrl, .fn = kw_i2c_act_notify, .obj = &control, .aux = EV_CTRL },
    { .sub = 0x02, .len = 2, .flags = KW_I2C_L_R,  .mem = &e1_status },
    { .sub = 0x10, .span = 3, .len = 4, .flags = KW_I2C_L_RW, .mem = e1_limit, .fn = kw_i2c_act_sem, .obj = &limit_sem },
};
KW_I2C_MAP_DEFINE(e1_map, e1_lines, 1, 0);
struct kw_i2c_port e1_a, e1_b;
static uint8_t e1_stage[2][4];

int e1_start(const struct kw_device *bus)
{
    int r = kw_i2c_map_bind(&e1_a, &e1_map, bus, 0x48, e1_stage[0], sizeof e1_stage[0]);

    if (r == KW_OK) {
        r = kw_i2c_map_bind(&e1_b, &e1_map, bus, 0x49, e1_stage[1], sizeof e1_stage[1]);
        if (r != KW_OK)
            (void)kw_i2c_map_unbind(&e1_a);
    }
    return r;
}
void e1_stop(void) { (void)kw_i2c_map_unbind(&e1_a); (void)kw_i2c_map_unbind(&e1_b); }
void e1_set_status(uint16_t v) { kw_i2c_map_set(&e1_map, &e1_status, &v, sizeof v); }

static void limiter_thread(void *arg)
{
    (void)arg;
    while (kw_sem_take(&limit_sem, KW_FOREVER) == KW_OK)
        seen.limits++;                  /* a limit has changed: kw_i2c_map_get(&e1_map, &copy, &e1_limit[n], 4) */
}

/* ---- E2: a large buffer -------------------------------------------------------------------------------------- */
uint8_t e2_buf[4096];
static const struct kw_i2c_line e2_lines[] = {
    { .sub = 0, .span = 4095, .len = 1, .flags = KW_I2C_L_RW, .mem = e2_buf,
      .fn = kw_i2c_act_notify, .obj = &control, .aux = EV_BUFFER },
};
KW_I2C_MAP_DEFINE(e2_map, e2_lines, 2, 0);
struct kw_i2c_port e2_port;

int  e2_start(const struct kw_device *bus) { return kw_i2c_map_bind(&e2_port, &e2_map, bus, 0x50, NULL, 0); }
void e2_stop(void) { (void)kw_i2c_map_unbind(&e2_port); }

static void control_thread(void *arg)
{
    uint32_t got;

    (void)arg;
    while (kw_thread_notify_wait(EV_CTRL | EV_BUFFER, KW_FOREVER, &got) == KW_OK) {
        seen.ctrl += (got & EV_CTRL) != 0u;
        seen.buffers += (got & EV_BUFFER) != 0u;
    }
}

/* ---- E3: frames that control threads; E4: the emergency ------------------------------------------------------ */
uint16_t e3_speed;
volatile uint32_t e4_outputs = 1;
static kw_msgq_t e3_jobs;
#define JOB_BYTES 8u
static uint32_t job_mem[4][(sizeof(struct kw_i2c_rec) + JOB_BYTES) / 4u];

static int e3_run(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    (void)l;
    if (a->len != 2u)
        return KW_EINVAL;               /* the frame is refused: NACK of its last byte, counted */
    e3_speed = (uint16_t)(a->data[0] | a->data[1] << 8);
    return kw_thread_resume(&worker);
}

static int e3_halt(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    (void)l;
    (void)a;
    return kw_thread_suspend(&worker);
}

static int e4_emergency(const struct kw_i2c_line *l, struct kw_i2c_acc *a)
{
    (void)l;
    (void)a;
    e4_outputs = 0;                     /* a product writes its register here: kw_reg_write32() */
    seen.emergencies++;
    return kw_thread_suspend(&worker);
}

static const struct kw_i2c_line e3_lines[] = {
    { .sub = 0x10, .len = 2, .flags = KW_I2C_L_W | KW_I2C_L_COUNT, .fn = e3_run },
    { .sub = 0x11, .len = 0, .flags = KW_I2C_L_W | KW_I2C_L_COUNT, .fn = e3_halt },
    { .sub = 0x12, .len = JOB_BYTES, .flags = KW_I2C_L_W | KW_I2C_L_COUNT, .fn = kw_i2c_act_msgq, .obj = &e3_jobs },
    { .sub = 0xE0, .len = 0, .flags = KW_I2C_L_W | KW_I2C_L_NOW | KW_I2C_L_NOCHK, .fn = e4_emergency },
};
KW_I2C_MAP_DEFINE(e3_map, e3_lines, 1, KW_I2C_MAP_NOINC, .check = kw_i2c_check_sum8, .chk_len = 1);
struct kw_i2c_port e3_port;
static uint8_t e3_stage[1u + JOB_BYTES + 1u];

int  e3_start(const struct kw_device *bus) { return kw_i2c_map_bind(&e3_port, &e3_map, bus, 0x60, e3_stage, sizeof e3_stage); }
void e3_stop(void) { (void)kw_i2c_map_unbind(&e3_port); }

static void worker_thread(void *arg)    /* runs while it is not suspended */
{
    (void)arg;
    for (;;) {
        seen.work++;
        (void)kw_thread_sleep(1);
    }
}

static void jobber_thread(void *arg)
{
    union { struct kw_i2c_rec rec; uint32_t room[(sizeof(struct kw_i2c_rec) + JOB_BYTES) / 4u]; } job;
    const uint8_t *data = (const uint8_t *)&job + offsetof(struct kw_i2c_rec, data);
    uint32_t i, sum;

    (void)arg;
    while (kw_msgq_recv(&e3_jobs, &job, KW_FOREVER) == KW_OK) {
        for (i = 0, sum = 0; i < job.rec.len; i++)
            sum += data[i];
        seen.job_sum += sum;
        seen.jobs++;
    }
}

/* ---- E5: a thread makes the answer --------------------------------------------------------------------------- */
static kw_msgq_t e5_asks;
static uint32_t ask_mem[2][sizeof(struct kw_i2c_rec) / 4u];
static const struct kw_i2c_line e5_lines[] = {
    { .sub = 0x40, .span = 7, .len = 16, .flags = KW_I2C_L_R | KW_I2C_L_HOLD, .fn = kw_i2c_act_msgq, .obj = &e5_asks },
};
KW_I2C_MAP_DEFINE(e5_map, e5_lines, 1, 0);
struct kw_i2c_port e5_port;
static uint8_t e5_stage[16];

int  e5_start(const struct kw_device *bus) { return kw_i2c_map_bind(&e5_port, &e5_map, bus, 0x61, e5_stage, sizeof e5_stage); }
void e5_stop(void) { (void)kw_i2c_map_unbind(&e5_port); }

/* Slow, so it cannot be done in the handler. Channel 7 takes longer than a hold may last. */
static uint32_t measure(uint32_t channel, uint8_t *out)
{
    uint32_t i;

    (void)kw_thread_sleep(channel == 7u ? KW_MS(KW_CFG_I2C_TARGET_HOLD_MS) + 5u : 2u);
    for (i = 0; i < 16u; i++)
        out[i] = (uint8_t)(channel << 4 | i);
    return 16;
}

static void meter_thread(void *arg)
{
    struct kw_i2c_rec ask;
    uint8_t data[16];
    uint32_t n;

    (void)arg;
    while (kw_msgq_recv(&e5_asks, &ask, KW_FOREVER) == KW_OK) {
        n = measure(ask.sub - 0x40u, data);
        /* KW_ENOENT: the time was up. The token sees to it that the answer does not go to a later question. */
        if (kw_i2c_map_reply(ask.port, ask.token, KW_OK, data, n) == KW_OK)
            seen.measured++;
        else
            seen.late++;
    }
}

/* ---- E6: a line for a while ---------------------------------------------------------------------------------- */
int e6_wait(uint32_t timeout)
{
    uint8_t byte = 0;
    kw_sem_t written;
    struct kw_i2c_dline line = {
        .line = { .sub = 0x80, .len = 1, .flags = KW_I2C_L_W, .mem = &byte, .fn = kw_i2c_act_sem, .obj = &written },
    };
    int r;

    kw_sem_init(&written, 0, 1);
    r = kw_i2c_map_add(&e1_map, &line);
    if (r == KW_OK) {
        r = kw_sem_take(&written, timeout);
        (void)kw_i2c_map_remove(&e1_map, &line);        /* on return nobody uses the stack of this function any more */
    }
    return r == KW_OK ? byte : r;
}

/* ---- E7: the raw events -------------------------------------------------------------------------------------- */
static uint8_t ring[64];
static uint32_t ring_put, ring_get;

static int stream(void *arg, uint32_t event, struct kw_i2c_txn *x)
{
    (void)arg;
    switch (event) {
    case KW_I2C_TEV_START:
        return (x->flags & KW_I2C_TF_READ) && ring_put == ring_get ? KW_I2C_T_NACK : KW_I2C_T_ACK;
    case KW_I2C_TEV_RX:
        if (ring_put - ring_get == sizeof ring) {
            seen.lost++;
            return KW_I2C_T_NACK;                       /* full: the other controller sees it */
        }
        ring[ring_put++ % sizeof ring] = x->buf[0];
        seen.bytes++;
        return KW_I2C_T_ACK;
    case KW_I2C_TEV_TX:                                 /* it reads back what it has written */
        if (ring_put == ring_get)
            return KW_I2C_T_NACK;
        x->buf = &ring[ring_get++ % sizeof ring];
        x->len = 1;
        return KW_I2C_T_ACK;
    default:
        seen.frames++;
        return KW_I2C_T_ACK;
    }
}
static const struct kw_i2c_target e7_target = { .fn = stream, .addr = 0x62 };
static const struct kw_device *e7_bus;

int e7_start(const struct kw_device *bus)
{
    e7_bus = bus;
    return kw_i2c_target_register(bus, &e7_target);
}
void e7_stop(void) { (void)kw_i2c_target_unregister(e7_bus, &e7_target); }

/* ---- threads ------------------------------------------------------------------------------------------------- */
int examples_init(uint8_t prio)
{
    static const struct { kw_thread_t *t; const char *name; void (*fn)(void *); } threads[] = {
        { &control, "control", control_thread }, { &limiter, "limiter", limiter_thread }, { &worker, "worker", worker_thread },
        { &jobber, "jobber", jobber_thread }, { &meter, "meter", meter_thread },
    };
    uint32_t i;
    int r = KW_OK;

    kw_sem_init(&limit_sem, 0, 1);
    kw_msgq_init(&e3_jobs, job_mem, sizeof job_mem[0], 4);
    kw_msgq_init(&e5_asks, ask_mem, sizeof ask_mem[0], 2);
    for (i = 0; i < sizeof threads / sizeof threads[0] && r == KW_OK; i++)
        r = kw_thread_create(threads[i].t, threads[i].name, threads[i].fn, NULL, stacks[i], sizeof stacks[i], prio,
                             KW_AFFINITY_ANY);
    return r != KW_OK ? r : kw_thread_suspend(&worker);         /* until frame 0x10 comes */
}
