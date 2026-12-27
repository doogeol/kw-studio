/* What another I2C controller can do to this system: examples.h says what each part is. A command is a constant, and
 * where the rules are not enough, a function that sees the frame as it stands on the bus and decides everything.
 *
 * Where the work is done, chosen command by command:
 *   in the interrupt handler      unlock_fn, vendor_fn, queue_fn, control_fn, emergency_fn
 *   an event wakes a thread       kw_i2c_do_sem, kw_i2c_do_notify, kw_i2c_do_msgq (with the data)
 *   a thread goes on the frame    KW_I2C_T_HOLD: download_fn, the meter; the clock is held until kw_i2c_frame_reply()
 * 다른 I2C 컨트롤러가 이 시스템에 할 수 있는 동작이다. 각 부분은 examples.h에 설명한다. 명령은 상수이며 규칙만으로 부족하면
 * 버스의 프레임을 그대로 보고 모든 것을 결정하는 함수를 쓴다. 명령마다 처리 위치를 고른다. 인터럽트 핸들러에서 unlock_fn,
 * vendor_fn, queue_fn, control_fn, emergency_fn을 실행한다. kw_i2c_do_sem, kw_i2c_do_notify, kw_i2c_do_msgq(데이터 포함)는
 * 이벤트로 스레드를 깨운다. KW_I2C_T_HOLD에서는 스레드가 프레임 처리를 이어 간다(download_fn, 계량기).
 * kw_i2c_frame_reply()까지 클록을 잡아 둔다. */
#include "examples.h"
#include <kw/kw.h>
#include <string.h>

volatile struct examples_seen seen;

static kw_thread_t notified, limiter, commander, programmer, worker, jobber, metering;
static uint32_t stacks[7][192];
#define EV_CTRL   0x0001u               /* notification bits of the thread `notified` / `notified` 스레드의 알림 비트 */
#define EV_BUFFER 0x0002u

/* ==== registers, and a command for a thread: no function of ours ======================================================
 * 레지스터와 스레드용 명령으로 자체 함수는 없다. */
static const uint8_t dev_id[2] = { 0x4B, 0x57 };
uint16_t dev_limit;
static uint16_t dev_status;
uint8_t dev_ctrl, dev_cal[16];
static kw_sem_t limit_changed;
static kw_msgq_t commands;
#define COMMAND_BYTES 34u               /* PARA and DATA / PARA와 DATA */
static uint32_t command_mem[2][(sizeof(struct kw_i2c_rec) + COMMAND_BYTES + 3u) / 4u];

static const struct kw_i2c_cmd reg_cmds[] = {
    { .sub = 0x00, .flags = KW_I2C_C_R, .data = 2, .mem = (void *)(uintptr_t)dev_id },
    { .sub = 0x02, .flags = KW_I2C_C_RW, .data = 2, .mem = &dev_limit,
      .at = KW_I2C_AT_DATA, .fn = kw_i2c_do_sem, .obj = &limit_changed },
    { .sub = 0x04, .flags = KW_I2C_C_R, .data = 2, .mem = &dev_status },
    { .sub = 0x10, .span = 15, .flags = KW_I2C_C_RW | KW_I2C_C_RUN, .mem = dev_cal },
    { .sub = 0x20, .flags = KW_I2C_C_RW, .data = 1, .mem = &dev_ctrl,
      .at = KW_I2C_AT_DATA, .fn = kw_i2c_do_notify, .obj = &notified, .aux = EV_CTRL },
    { .sub = 0x30, .flags = KW_I2C_C_W | KW_I2C_C_LEN_ALL, .len = 1, .para = 2, .data = COMMAND_BYTES - 2u,
      .at = KW_I2C_AT_STOP, .fn = kw_i2c_do_msgq, .obj = &commands },
};
static const struct kw_i2c_unit reg_unit = { .cmds = reg_cmds, .n = 6, .sub_len = 1 };

void device_set_status(uint16_t v) { kw_i2c_val_set(&dev_status, &v, sizeof v); }

static void limiter_thread(void *arg)
{
    (void)arg;
    while (kw_sem_take(&limit_changed, KW_FOREVER) == KW_OK)
        seen.limits++;                  /* the limit has changed: kw_i2c_val_get(&copy, &dev_limit, 2)
                                         * 한도가 바뀌면 kw_i2c_val_get(&copy, &dev_limit, 2)로 읽는다. */
}

static void commander_thread(void *arg)
{
    union { struct kw_i2c_rec rec; uint32_t room[sizeof command_mem[0] / 4u]; } m;
    const uint8_t *data = (const uint8_t *)&m + offsetof(struct kw_i2c_rec, data);
    uint32_t i;

    (void)arg;
    while (kw_msgq_recv(&commands, &m, KW_FOREVER) == KW_OK) {
        for (i = 0; i < m.rec.len; i++)
            seen.command_sum += data[i];
        seen.commands++;
    }
}

/* ==== vendor commands: logic at every byte, and lengths that only the frame itself tells ==============================
 * 벤더 명령은 바이트마다 처리하고 길이는 프레임 자체에서만 알 수 있다. */
volatile uint8_t dev_unlocked;

/* 0x5A | key[4]: refused at the first wrong byte.
 * 0x5A | key[4]에서 처음 틀린 바이트가 나오면 거부한다. */
static int unlock_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    static const uint8_t key[4] = { 0xC0, 0xDE, 0x12, 0x34 };

    if (ev == KW_I2C_AT_BYTE)
        return f->byte == key[f->got - 1u] ? KW_I2C_T_ACK : KW_I2C_T_NACK;
    dev_unlocked = (ev == KW_I2C_AT_DATA);                  /* all four were right; KW_I2C_AT_ERR locks again
                                                             * 네 바이트 모두 맞았다. KW_I2C_AT_ERR에서 다시 잠근다. */
    return KW_I2C_T_ACK;
}

/* 0x40 | op | arguments | block | CRC. Bits 0 and 1 of op: how many arguments of 2 bytes follow. Bit 7: there is a
 * block, and the last argument byte is its length. The CRC goes over every byte from DEV+W on.
 * 0x40 | op | 인자 | 블록 | CRC 형식이다. op의 비트 0과 1은 뒤따르는 2바이트 인자의 개수다. 비트 7이 설정되면 블록이 있고
 * 마지막 인자 바이트가 블록 길이다. CRC는 DEV+W부터 모든 바이트에 적용한다. */
static int vendor_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    const uint8_t *para = kw_i2c_frame_para(f);

    if (ev == KW_I2C_AT_PARA) {
        if (f->p == 1u && (para[0] & 3u)) {                 /* the opcode is in: the arguments, then this point again
                                                             * 연산 코드를 받았다. 인자를 받은 뒤 여기로 돌아온다. */
            kw_i2c_frame_set(f, 1u + 2u * (para[0] & 3u), 1u);
            return KW_I2C_T_ACK;
        }
        kw_i2c_frame_set(f, f->p, (f->p > 1u && (para[0] & 0x80u) ? para[f->p - 1u] : 0u) + 1u);
        return f->n + f->d > f->cap ? KW_I2C_T_NACK : KW_I2C_T_ACK;     /* refused at the byte that says the length
             * 길이를 알리는 바이트에서 거부한다. */
    }
    if (kw_i2c_pec(0, f->b, f->n) != 0u)                    /* KW_I2C_AT_DATA: the CRC byte, before its ACK
                                                             * KW_I2C_AT_DATA에서 CRC 바이트에 ACK를 보내기 전이다. */
        return KW_I2C_T_NACK;
    seen.vendor_op = para[0];
    seen.vendor_block = f->d - 1u;
    seen.vendor++;
    return KW_I2C_T_ACK;
}

static const struct kw_i2c_cmd vendor_cmds[] = {
    { .sub = 0x40, .flags = KW_I2C_C_W, .para = 1, .at = KW_I2C_AT_PARA | KW_I2C_AT_DATA, .fn = vendor_fn },
    { .sub = 0x5A, .flags = KW_I2C_C_W, .data = 4, .at = KW_I2C_AT_BYTE | KW_I2C_AT_DATA | KW_I2C_AT_ERR, .fn = unlock_fn },
};
static const struct kw_i2c_unit vendor_unit = { .cmds = vendor_cmds, .n = 2, .sub_len = 1 };

/* ==== download: a state over many frames ==============================================================================
 * 여러 프레임에 걸쳐 상태를 유지하는 다운로드 */
#define PAGE 16u
uint8_t dl_image[IMAGE_MAX];
static struct download {
    uint32_t size, off;                 /* of the image; of the page that is being filled / 이미지와 현재 채우는 페이지의 값 */
    uint32_t job, job_len, token;       /* for the thread: where the page goes; the hold that waits for it, or 0
                                         * 스레드가 쓸 페이지 목적지와 이를 기다리는 hold 또는 0 */
    uint8_t  fill, seq, open;
    uint8_t  busy;                      /* the thread has the page / 스레드가 페이지를 갖고 있다. */
    uint8_t  page[PAGE];
} dl;
static kw_sem_t page_full;

static void page_to_thread(struct download *s, uint32_t len, uint32_t token)
{
    s->job = s->off;
    s->job_len = len;
    s->token = token;
    s->busy = 1;
    s->off += len;
    (void)kw_sem_give(&page_full);
}

static int download_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    struct download *s = f->arg;
    const uint8_t *para = kw_i2c_frame_para(f);

    if (ev == KW_I2C_AT_ERR) {                              /* a broken frame ends the download
                                                             * 깨진 프레임이 오면 다운로드를 끝낸다. */
        s->open = 0;
        return KW_I2C_T_ACK;
    }
    switch (f->sub) {
    case 0xD0:                                              /* at PARA: size[4] / PARA에서 size[4]를 받는다. */
        memcpy(&s->size, para, 4);
        if (s->busy || s->size > IMAGE_MAX)
            return KW_I2C_T_NACK;
        s->off = 0;
        s->fill = s->seq = 0;
        s->open = 1;
        return KW_I2C_T_ACK;
    case 0xD1:
        if (ev == KW_I2C_AT_PARA) {                         /* the number of the frame: a wrong one is refused before any data
                                                             * 프레임 번호가 틀리면 데이터를 받기 전에 거부한다. */
            if (!s->open || s->busy || para[0] != s->seq)
                return KW_I2C_T_NACK;
            kw_i2c_frame_recv(f, s->page + s->fill, PAGE - s->fill);
            return KW_I2C_T_ACK;
        }
        if (ev == KW_I2C_AT_DATA) {                         /* the page is full / 페이지가 가득 찼다. */
            if (s->off + PAGE > s->size)
                return KW_I2C_T_NACK;
            page_to_thread(s, PAGE, f->token);
            return KW_I2C_T_HOLD;
        }
        s->fill = (uint8_t)((s->fill + f->got) % PAGE);     /* at STOP / STOP 시점 */
        s->seq++;
        return KW_I2C_T_ACK;
    default:                                                /* 0xD2, at STOP / 0xD2의 STOP 시점 */
        if (s->open && s->off + s->fill == s->size) {
            seen.images++;
            if (s->fill != 0u)
                page_to_thread(s, s->fill, 0u);
        }
        s->open = 0;
        return KW_I2C_T_ACK;
    }
}

static void programmer_thread(void *arg)
{
    uint32_t token;

    (void)arg;
    while (kw_sem_take(&page_full, KW_FOREVER) == KW_OK) {
        token = dl.token;
        (void)kw_thread_sleep(1);                           /* a flash takes its time / 플래시 작업에는 시간이 걸린다. */
        memcpy(dl_image + dl.job, dl.page, dl.job_len);
        seen.pages++;
        dl.busy = 0;
        if (token != 0u) {
            kw_i2c_frame_recv(&dev_port.f, dl.page, PAGE);  /* the frame goes on in the same page
                                                             * 같은 페이지에서 프레임을 이어 간다. */
            (void)kw_i2c_frame_reply(&dev_port, token, KW_I2C_T_ACK);
        }
    }
}

static const struct kw_i2c_cmd dl_cmds[] = {
    { .sub = 0xD0, .flags = KW_I2C_C_W, .para = 4, .at = KW_I2C_AT_PARA | KW_I2C_AT_ERR, .fn = download_fn },
    { .sub = 0xD1, .flags = KW_I2C_C_W | KW_I2C_C_VAR, .para = 1, .data = 0xFFFF,
      .at = KW_I2C_AT_PARA | KW_I2C_AT_DATA | KW_I2C_AT_STOP | KW_I2C_AT_ERR, .fn = download_fn },
    { .sub = 0xD2, .flags = KW_I2C_C_W, .at = KW_I2C_AT_STOP, .fn = download_fn },
};
static const struct kw_i2c_unit dl_unit = { .cmds = dl_cmds, .n = 3, .sub_len = 1 };

/* ==== a queue of events: another answer to every read; one function on two addresses ==================================
 * 이벤트 큐는 읽을 때마다 다른 응답을 보낸다. 함수 하나를 두 주소에 쓴다. */
#define DEVICE_ADDR 0x48u
#define ALERT_ADDR  0x0Cu
static struct events { uint8_t ring[32], head, tail, alert, out, given; } events;

static int queue_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    struct events *q = f->arg;

    switch (ev) {
    case KW_I2C_AT_SUB:                                     /* a write is for the other units of the address
                                                             * 쓰기는 해당 주소의 다른 유닛이 처리한다. */
        return (f->b[0] & 1u) ? KW_I2C_T_ACK : KW_I2C_F_PASS;
    case KW_I2C_AT_READ:
        q->given = 0;
        if (f->b[f->rd] >> 1 == ALERT_ADDR) {               /* the address of who has called, once
                                                             * 호출한 쪽의 주소를 한 번 쓴다. */
            if (!q->alert)
                return KW_I2C_T_NACK;
            q->alert = 0;
            q->out = DEVICE_ADDR << 1;
            kw_i2c_frame_send(f, &q->out, 1);
            return KW_I2C_T_ACK;
        }
        /* fall through */
    case KW_I2C_AT_TX:                                      /* one more byte is wanted / 한 바이트를 더 요청했다. */
        if (f->b[f->rd] >> 1 == ALERT_ADDR)
            return KW_I2C_T_NACK;
        q->out = 0;
        if (q->head != q->tail) {
            q->out = q->ring[q->tail];
            q->tail = (q->tail + 1u) % sizeof q->ring;
            q->given++;
        }
        kw_i2c_frame_send(f, &q->out, 1);
        return KW_I2C_T_ACK;
    default:                                                /* at STOP: an event that did not go out comes back
                                                             * STOP에서 전송되지 않은 이벤트는 돌아온다. */
        if (q->given > f->got)
            q->tail = (uint8_t)((q->tail + sizeof q->ring - (q->given - f->got)) % sizeof q->ring);
        return KW_I2C_T_ACK;
    }
}
static const struct kw_i2c_cmd queue_cmd = {
    .flags = KW_I2C_C_R, .at = KW_I2C_AT_SUB | KW_I2C_AT_READ | KW_I2C_AT_TX | KW_I2C_AT_STOP, .fn = queue_fn,
};
static const struct kw_i2c_unit queue_unit = { .any = &queue_cmd, .sub_len = 0 };

void device_event(uint8_t e)
{
    static const uint8_t one = 1;
    uint8_t next = (uint8_t)((events.head + 1u) % sizeof events.ring);

    kw_i2c_val_set(&events.ring[events.head], &e, 1);
    kw_i2c_val_set(&events.head, &next, 1);                 /* now queue_fn() may see it / 이제 queue_fn()이 볼 수 있다. */
    kw_i2c_val_set(&events.alert, &one, 1);
}

/* ---- the device: four units on one address, one of them on a second --------------------------------------------------
 * 장치의 유닛 4개가 주소 하나를 공유하고 그중 하나는 두 번째 주소도 쓴다. */
struct kw_i2c_port dev_port, alert_port;
static uint8_t dev_room[48], alert_room[2];
static struct kw_i2c_use dev_uses[4], alert_use;

int device_start(const struct kw_device *bus)
{
    static const struct kw_i2c_target dev_as = { .addr = DEVICE_ADDR }, alert_as = { .addr = ALERT_ADDR };
    static const struct { const struct kw_i2c_unit *unit; void *arg; } units[4] = {
        { &reg_unit, NULL }, { &vendor_unit, NULL }, { &dl_unit, &dl }, { &queue_unit, &events },
    };
    uint32_t i;
    int r = kw_i2c_port_bind(&dev_port, bus, &dev_as, dev_room, sizeof dev_room);

    if (r != KW_OK)
        return r;
    for (i = 0; i < 4u && r == KW_OK; i++)
        r = kw_i2c_port_attach(&dev_port, &dev_uses[i], units[i].unit, units[i].arg, 0);
    if (r == KW_OK)
        r = kw_i2c_port_bind(&alert_port, bus, &alert_as, alert_room, sizeof alert_room);
    if (r == KW_OK)
        r = kw_i2c_port_attach(&alert_port, &alert_use, &queue_unit, &events, 0);
    if (r != KW_OK)
        device_stop();
    return r;
}
void device_stop(void) { (void)kw_i2c_port_unbind(&dev_port); (void)kw_i2c_port_unbind(&alert_port); }

int device_wait(uint32_t timeout)
{
    uint8_t byte = 0;
    kw_sem_t written;
    struct kw_i2c_use use;
    const struct kw_i2c_cmd cmd = { .sub = 0x80, .flags = KW_I2C_C_W, .data = 1, .mem = &byte,
                                    .at = KW_I2C_AT_DATA, .fn = kw_i2c_do_sem, .obj = &written };
    const struct kw_i2c_unit unit = { .cmds = &cmd, .n = 1, .sub_len = 1 };
    int r;

    kw_sem_init(&written, 0, 1);
    r = kw_i2c_port_attach(&dev_port, &use, &unit, NULL, 0);
    if (r == KW_OK) {
        r = kw_sem_take(&written, timeout);
        (void)kw_i2c_port_detach(&dev_port, &use);          /* on return nobody uses the stack of this function any more
                                                             * 반환하면 이 함수의 스택을 더 이상 아무도 쓰지 않는다. */
    }
    return r == KW_OK ? byte : r;
}

/* ==== a large buffer ==================================================================================================
 * 큰 버퍼 */
uint8_t buffer_mem[4096];

/* Straight into the memory and out of it: the room of the port keeps no byte of it.
 * 메모리에 직접 쓰고 읽는다. 포트 저장 공간에는 한 바이트도 남기지 않는다. */
static int buffer_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    if (ev == KW_I2C_AT_PARA)
        kw_i2c_frame_recv(f, buffer_mem + f->idx, f->d);
    else if (ev == KW_I2C_AT_READ)
        kw_i2c_frame_send(f, buffer_mem + f->idx, sizeof buffer_mem - f->idx);
    else if (!(f->b[f->rd] & 1u) && f->got != 0u)           /* at STOP of a write / 쓰기의 STOP 시점 */
        return kw_thread_notify(&notified, EV_BUFFER);
    return KW_I2C_T_ACK;
}
static const struct kw_i2c_cmd buffer_cmds[] = {
    { .sub = 0, .span = 4095, .flags = KW_I2C_C_RW | KW_I2C_C_RUN, .at = KW_I2C_AT_PARA | KW_I2C_AT_READ | KW_I2C_AT_STOP,
      .fn = buffer_fn },
};
static const struct kw_i2c_unit buffer_unit = { .cmds = buffer_cmds, .n = 1, .sub_len = 2 };
struct kw_i2c_port buffer_port;
static struct kw_i2c_use buffer_use;
static uint8_t buffer_room[4];

/* One unit on one address.
 * 주소 하나에 유닛 하나를 둔다. */
static int serve(struct kw_i2c_port *p, struct kw_i2c_use *u, const struct kw_i2c_unit *unit, const struct kw_device *bus,
                 uint16_t addr, uint8_t *room, uint32_t cap)
{
    const struct kw_i2c_target as = { .addr = addr };
    int r = kw_i2c_port_bind(p, bus, &as, room, cap);

    return r == KW_OK ? kw_i2c_port_attach(p, u, unit, NULL, 0) : r;
}

int buffer_start(const struct kw_device *bus)
{
    return serve(&buffer_port, &buffer_use, &buffer_unit, bus, 0x50, buffer_room, sizeof buffer_room);
}
void buffer_stop(void) { (void)kw_i2c_port_unbind(&buffer_port); }

static void notified_thread(void *arg)
{
    uint32_t got;

    (void)arg;
    while (kw_thread_notify_wait(EV_CTRL | EV_BUFFER, KW_FOREVER, &got) == KW_OK) {
        seen.ctrl += (got & EV_CTRL) != 0u;
        seen.buffers += (got & EV_BUFFER) != 0u;
    }
}

/* ==== frames that control threads =====================================================================================
 * 스레드를 제어하는 프레임 */
uint16_t control_speed;
volatile uint32_t outputs = 1;
#define JOB_BYTES 8u
struct job { uint32_t len; uint8_t data[JOB_BYTES]; };
static kw_msgq_t jobs;
static struct job job_mem[4];

/* command | count | data[count] | sum: the sum of all bytes from the command on is 0.
 * command | count | data[count] | sum 형식으로 command부터 모든 바이트를 더하면 0이다. */
static int control_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    const uint8_t *data = kw_i2c_frame_data(f);
    uint32_t i, sum = 0;
    struct job job;

    if (ev == KW_I2C_AT_LEN) {
        if (f->len > JOB_BYTES)
            return KW_I2C_T_NACK;
        kw_i2c_frame_set(f, 0u, f->len + 1u);               /* the count does not count the sum
                                                             * count에는 sum을 포함하지 않는다. */
        return KW_I2C_T_ACK;
    }
    for (i = 1; i < f->n; i++)                              /* at DATA, the last byte: a frame that is refused does nothing
                                                             * DATA의 마지막 바이트다. 거부한 프레임은 아무 일도 하지 않는다. */
        sum += f->b[i];
    if ((sum & 0xFFu) != 0u)
        return KW_I2C_T_NACK;
    switch (f->sub) {
    case 0x10:                                              /* run, with a speed / 속도를 지정해 실행 */
        if (f->len != 2u)
            return KW_I2C_T_NACK;
        control_speed = (uint16_t)(data[0] | data[1] << 8);
        return kw_thread_resume(&worker);
    case 0x11:                                              /* halt / 정지 */
        return kw_thread_suspend(&worker);
    default:                                                /* a job / 작업 하나 */
        job.len = f->len;
        memset(job.data, 0, sizeof job.data);
        memcpy(job.data, data, f->len);
        return kw_msgq_send(&jobs, &job, KW_NO_WAIT);
    }
}

static int emergency_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    (void)f;
    (void)ev;
    outputs = 0;                        /* a product writes its register here: kw_reg_write32()
                                         * 제품에서는 여기서 kw_reg_write32()로 레지스터에 쓴다. */
    seen.emergencies++;
    return kw_thread_suspend(&worker);
}

static const struct kw_i2c_cmd control_cmds[] = {
    { .sub = 0x10, .span = 2, .flags = KW_I2C_C_W, .len = 1, .at = KW_I2C_AT_LEN | KW_I2C_AT_DATA, .fn = control_fn },
    { .sub = 0xE0, .flags = KW_I2C_C_W, .at = KW_I2C_AT_SUB, .fn = emergency_fn },
};
static const struct kw_i2c_unit control_unit = { .cmds = control_cmds, .n = 2, .sub_len = 1 };
struct kw_i2c_port control_port;
static struct kw_i2c_use control_use;
static uint8_t control_room[3u + JOB_BYTES + 1u];

int control_start(const struct kw_device *bus)
{
    return serve(&control_port, &control_use, &control_unit, bus, 0x60, control_room, sizeof control_room);
}
void control_stop(void) { (void)kw_i2c_port_unbind(&control_port); }

static void worker_thread(void *arg)    /* runs while it is not suspended / 일시 중지되지 않은 동안 실행한다. */
{
    (void)arg;
    for (;;) {
        seen.work++;
        (void)kw_thread_sleep(1);
    }
}

static void jobber_thread(void *arg)
{
    struct job job;
    uint32_t i;

    (void)arg;
    while (kw_msgq_recv(&jobs, &job, KW_FOREVER) == KW_OK) {
        for (i = 0; i < job.len; i++)
            seen.job_sum += job.data[i];
        seen.jobs++;
    }
}

/* ==== a thread makes the answer =======================================================================================
 * 스레드가 응답을 만든다. */
static kw_msgq_t asks;
static uint32_t ask_mem[2][(sizeof(struct kw_i2c_rec) + 3u) / 4u];
static const struct kw_i2c_cmd meter_cmds[] = {
    { .sub = 0x40, .span = 7, .flags = KW_I2C_C_R | KW_I2C_C_HOLD, .at = KW_I2C_AT_READ, .fn = kw_i2c_do_msgq, .obj = &asks },
};
static const struct kw_i2c_unit meter_unit = { .cmds = meter_cmds, .n = 1, .sub_len = 1 };
struct kw_i2c_port meter_port;
static struct kw_i2c_use meter_use;
static uint8_t meter_room[3];

int meter_start(const struct kw_device *bus)
{
    return serve(&meter_port, &meter_use, &meter_unit, bus, 0x61, meter_room, sizeof meter_room);
}
void meter_stop(void) { (void)kw_i2c_port_unbind(&meter_port); }

/* Slow, so it cannot be done in the handler. Channel 7 takes longer than a hold may last.
 * 느려서 핸들러에서 처리할 수 없다. 채널 7은 hold 허용 시간보다 오래 걸린다. */
static void measure(uint32_t channel, uint8_t out[16])
{
    uint32_t i;

    (void)kw_thread_sleep(channel == 7u ? KW_MS(KW_CFG_I2C_TARGET_HOLD_MS) + 5u : 2u);
    for (i = 0; i < 16u; i++)
        out[i] = (uint8_t)(channel << 4 | i);
}

static void metering_thread(void *arg)
{
    static uint8_t data[2][16];         /* the other controller may still read one while the next is made
                                         * 다음 것을 만드는 동안 다른 컨트롤러가 이전 것을 계속 읽을 수 있다. */
    struct kw_i2c_rec ask;
    uint32_t k = 0;

    (void)arg;
    while (kw_msgq_recv(&asks, &ask, KW_FOREVER) == KW_OK) {
        k ^= 1u;
        measure(ask.sub - 0x40u, data[k]);
        kw_i2c_frame_send(&ask.port->f, data[k], 16);
        /* KW_ENOENT: the time was up. The token sees to it that the answer does not go to a later question.
         * KW_ENOENT는 시간이 다 됐다는 뜻이다. 토큰이 다음 요청에 이 응답이 전달되지 않게 한다. */
        if (kw_i2c_frame_reply(ask.port, ask.token, KW_I2C_T_ACK) == KW_OK)
            seen.measured++;
        else
            seen.late++;
    }
}

/* ==== the raw events ==================================================================================================
 * 원시 이벤트 */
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
            return KW_I2C_T_NACK;                           /* full: the other controller sees it
                                                             * 가득 차면 다른 컨트롤러도 이를 알 수 있다. */
        }
        ring[ring_put++ % sizeof ring] = x->buf[0];
        seen.bytes++;
        return KW_I2C_T_ACK;
    case KW_I2C_TEV_TX:                                     /* it reads back what it has written / 자신이 쓴 값을 다시 읽는다. */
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
static const struct kw_i2c_target stream_target = { .fn = stream, .addr = 0x62 };
static const struct kw_device *stream_bus;

int stream_start(const struct kw_device *bus)
{
    stream_bus = bus;
    return kw_i2c_target_register(bus, &stream_target);
}
void stream_stop(void) { (void)kw_i2c_target_unregister(stream_bus, &stream_target); }

/* ---- threads ---------------------------------------------------------------------------------------------------------
 * 스레드 */
int examples_init(uint8_t prio)
{
    static const struct { kw_thread_t *t; const char *name; void (*fn)(void *); } threads[] = {
        { &notified, "notified", notified_thread }, { &limiter, "limiter", limiter_thread },
        { &commander, "commander", commander_thread }, { &programmer, "programmer", programmer_thread },
        { &worker, "worker", worker_thread }, { &jobber, "jobber", jobber_thread }, { &metering, "meter", metering_thread },
    };
    uint32_t i;
    int r = KW_OK;

    kw_sem_init(&limit_changed, 0, 1);
    kw_sem_init(&page_full, 0, 1);
    kw_msgq_init(&commands, command_mem, sizeof command_mem[0], 2);
    kw_msgq_init(&jobs, job_mem, sizeof job_mem[0], 4);
    kw_msgq_init(&asks, ask_mem, sizeof ask_mem[0], 2);
    for (i = 0; i < sizeof threads / sizeof threads[0] && r == KW_OK; i++)
        r = kw_thread_create(threads[i].t, threads[i].name, threads[i].fn, NULL, stacks[i], sizeof stacks[i], prio,
                             KW_AFFINITY_ANY);
    return r != KW_OK ? r : kw_thread_suspend(&worker);         /* until the command 0x10 comes / 명령 0x10이 올 때까지 */
}
