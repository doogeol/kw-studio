/* The examples of samples/i2c_target on one or two simulated cores. The other controller of the bus is tests/emu/kernel/run_i2c.py;
 * it chooses with `want` which own addresses are served and looks at the results in RAM.
 * 모의 코어 하나 또는 두 개에서 samples/i2c_target의 예제를 실행한다. 버스의 다른 컨트롤러인 tests/emu/kernel/run_i2c.py가
 * `want`로 응답할 자체 주소를 고르고 RAM의 결과를 확인한다. */
#include "../kernel/test_image.h"
#include "../../../samples/i2c_target/examples.h"
#include "devicetree_generated.h"
#include <string.h>

FATAL_ENDS_THE_RUN

/* Frames of every shape for random commands of the runner, on 0x51 with SUB of 1 byte. The function works out nothing of its own but
 * the number of bytes: echo_log tells what it was given, and the answer is what came.
 * 0x51에서 1바이트 SUB로 실행기의 무작위 명령에 대해 모든 형태의 프레임을 만든다. 함수는 바이트 수만 계산한다. echo_log는 받은
 * 내용을 알려 주고 응답은 받은 그대로다. */
#define ECHO_MAX 24u
KW_USED volatile uint8_t  echo_mem[64];     /* PARA and DATA of the last frame / 마지막 프레임의 PARA와 DATA */
KW_USED volatile uint32_t echo_frames, echo_len, echo_bytes;
static uint8_t echo_page[5];

/* SUB: 0 to 7 bytes of PARA in bits 2 to 0, DATA of 0 to 15 bytes in bits 6 to 3; bit 7: LEN stands in front and says how many
 * bytes of DATA there are.
 * SUB의 비트 2~0은 PARA 길이 0~7바이트, 비트 6~3은 DATA 길이 0~15바이트다. 비트 7을 설정하면 앞에 LEN이 와서 DATA의 바이트
 * 수를 지정한다. */
static int echo_fn(struct kw_i2c_frame *f, uint32_t ev)
{
    static uint32_t at;

    switch (ev) {
    case KW_I2C_AT_SUB:
        at = 0;
        kw_i2c_frame_set(f, f->sub & 7u, f->sub >> 3 & 15u);
        return KW_I2C_T_ACK;
    case KW_I2C_AT_BYTE:                                    /* every byte by itself / 한 바이트씩 따로 처리한다 */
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
/* SUB 0x80 to 0x87: LEN counts DATA, PARA of 0 to 7 bytes, DATA in pieces of 5 bytes through memory of the function.
 * SUB 0x80~0x87에서는 LEN이 DATA 바이트 수를 나타낸다. PARA는 0~7바이트이며 DATA는 함수의 메모리를 거쳐 5바이트씩 나눈다. */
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

KW_USED volatile uint32_t ready, want, have;    /* the runner may begin; set of addresses that it wants, and that is served
                                                 * 실행기가 시작할 수 있는지, 원하는 주소 집합과 실제 응답하는 주소 집합 */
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
        now = want;                 /* once: the runner may change it at any time / 실행기가 언제든 바꿀 수 있어 한 번만 읽는다 */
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
