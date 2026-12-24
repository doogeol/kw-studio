/* The examples of samples/i2c_target on one or two simulated cores. The other controller of the bus is tests/emu/kernel/run_i2c.py;
 * it chooses with `want` which own addresses are served and looks at the results in RAM. */
#include "../kernel/test_image.h"
#include "../../../samples/i2c_target/examples.h"
#include "devicetree_generated.h"
#include <string.h>

FATAL_ENDS_THE_RUN

/* Frames of every shape for random commands of the runner, on 0x51 with SUB of 1 byte. The function works out nothing of its own but
 * the number of bytes: echo_log tells what it was given, and the answer is what came. */
#define ECHO_MAX 24u
KW_USED volatile uint8_t  echo_mem[64];     /* PARA and DATA of the last frame */
KW_USED volatile uint32_t echo_frames, echo_len, echo_bytes;
static uint8_t echo_page[5];

/* SUB: 0 to 7 bytes of PARA in bits 2 to 0, DATA of 0 to 15 bytes in bits 6 to 3; bit 7: LEN stands in front and says how many
 * bytes of DATA there are. */
static int echo_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    static uint32_t at;

    switch (ev) {
    case KW_I2C_AT_SUB:
        at = 0;
        kw_i2c_frame_set(f, f->sub & 7u, f->sub >> 3 & 15u);
        return KW_I2C_T_ACK;
    case KW_I2C_AT_BYTE:                                    /* every byte by itself */
        echo_mem[at++] = f->byte;
        return KW_I2C_T_ACK;
    case KW_I2C_AT_READ:
        kw_i2c_frame_send(f, kw_i2c_frame_para(f), f->p);
        return KW_I2C_T_ACK;
    default:
        echo_len = at;
        echo_bytes = f->got;
        echo_frames++;
        return KW_I2C_T_ACK;
    }
}
/* SUB 0x80 to 0x87: LEN counts DATA, PARA of 0 to 7 bytes, DATA in pieces of 5 bytes through memory of the function. */
static int pages_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    static uint32_t from;
    uint32_t i;

    switch (ev) {
    case KW_I2C_AT_LEN:
        if (f->len > ECHO_MAX)
            return KW_I2C_T_NACK;
        kw_i2c_frame_set(f, f->idx, f->len);
        return KW_I2C_T_ACK;
    case KW_I2C_AT_PARA:
        for (i = 0; i < f->p; i++)
            echo_mem[i] = kw_i2c_frame_para(f)[i];
        from = 0;
        kw_i2c_frame_recv(f, echo_page, sizeof echo_page);
        return KW_I2C_T_ACK;
    case KW_I2C_AT_DATA:
        for (i = from; i < f->got; i++)
            echo_mem[f->p + i] = echo_page[i - from];
        from = f->got;
        kw_i2c_frame_recv(f, echo_page, sizeof echo_page);
        return KW_I2C_T_ACK;
    default:
        echo_len = f->p + f->got;
        echo_bytes = f->got;
        echo_frames++;
        return KW_I2C_T_ACK;
    }
}
static const struct kw_i2c_cmd echo_cmds[] = {
    { .sub = 0x00, .span = 0x7F, .flags = KW_I2C_C_RW,
      .at = KW_I2C_AT_SUB | KW_I2C_AT_BYTE | KW_I2C_AT_READ | KW_I2C_AT_STOP, .fn = echo_fn },
    { .sub = 0x80, .span = 7, .flags = KW_I2C_C_W, .len = 1,
      .at = KW_I2C_AT_LEN | KW_I2C_AT_PARA | KW_I2C_AT_DATA | KW_I2C_AT_STOP, .fn = pages_fn },
};
static const struct kw_i2c_unit echo_unit = { .cmds = echo_cmds, .n = 2, .sub_len = 1 };
static struct kw_i2c_port echo_port;
static struct kw_i2c_use echo_use;
static uint8_t echo_room[32];

KW_USED volatile uint32_t ready, want, have;    /* the runner may begin; set of addresses that it wants, and that is served */
KW_USED volatile int32_t wait_result;
static kw_thread_t main_thread, wait_thread;
static uint32_t main_stack[256] TEST_STACK, wait_stack[256] TEST_STACK;
static kw_sem_t wait_go;

#define MUST(c) do { if (!(c)) finish(0x100u + __LINE__); } while (0)

static void waits(void *arg)
{
    (void)arg;
    while (kw_sem_take(&wait_go, KW_FOREVER) == KW_OK)
        wait_result = device_wait(400);
}

static void serve(void *arg)
{
    static const struct kw_i2c_target echo_as = { .addr = 0x51 };
    const struct kw_device *bus = KW_DT_ALIAS_I2C0;
    uint32_t i, now;

    (void)arg;
    MUST(kw_dev_init(1) == 0 && kw_dev_is_ready(bus));
    ready = 1;
    for (;;) {
        now = want;                 /* once: the runner may change it at any time */
        switch (now) {
        case 1:
            MUST(device_start(bus) == KW_OK && buffer_start(bus) == KW_OK && control_start(bus) == KW_OK);
            break;
        case 2:
            device_set_status(0xBEEF);
            for (i = 0; i < 5u; i++)
                device_event((uint8_t)(0xE0u + i));
            (void)kw_sem_give(&wait_go);
            break;
        case 3:
            device_stop();
            buffer_stop();
            control_stop();
            MUST(meter_start(bus) == KW_OK && stream_start(bus) == KW_OK);
            MUST(kw_i2c_port_bind(&echo_port, bus, &echo_as, echo_room, sizeof echo_room) == KW_OK);
            MUST(kw_i2c_port_attach(&echo_port, &echo_use, &echo_unit, NULL, 0) == KW_OK);
            break;
        case 4:
            meter_stop();
            stream_stop();
            MUST(kw_i2c_port_unbind(&echo_port) == KW_OK && bus->state->refs == 0u);
            finish(0);
        default:
            break;
        }
        have = now;
        while (want == now)
            (void)kw_thread_sleep(1);
    }
}

int main(void)
{
    kw_kernel_init();
    MUST(kw_dev_init(0) == 0);
    kw_sem_init(&wait_go, 0, 1);
    MUST(examples_init(8) == KW_OK);
    MUST(kw_thread_create(&main_thread, "serve", serve, NULL, main_stack, sizeof main_stack, 6, KW_CORE(0)) == KW_OK);
    MUST(kw_thread_create(&wait_thread, "waits", waits, NULL, wait_stack, sizeof wait_stack, 7, KW_AFFINITY_ANY) == KW_OK);
    (void)kw_arch_start_secondaries();
    kw_kernel_start();
    return 0;
}
