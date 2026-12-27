/* The examples of samples/i2c_target: what another I2C controller can do to this system, from a register without a line
 * of code to commands that no table could describe. Each address has a start function, which returns KW_OK or the error
 * of kw_i2c_port_bind(), kw_i2c_port_attach() or kw_i2c_target_register(), and a stop function. A controller has only a
 * few own addresses (KW_CFG_I2C_TARGET_SLOTS), so nobody starts all of them on one.
 * samples/i2c_target의 예제다. 코드 한 줄 없이 쓰는 레지스터부터 표로 표현할 수 없는 명령까지 다른 I2C 컨트롤러가 이 시스템에
 * 할 수 있는 동작을 보여 준다. 각 주소에는 시작 함수와 정지 함수가 있다. 시작 함수는 KW_OK 또는 kw_i2c_port_bind(),
 * kw_i2c_port_attach(), kw_i2c_target_register()의 오류를 반환한다. 컨트롤러의 자체 주소는 몇
 * 개뿐이므로(KW_CFG_I2C_TARGET_SLOTS) 하나에서 전부 시작하지 않는다. */
#ifndef I2C_EXAMPLES_H
#define I2C_EXAMPLES_H

#include <kw/drivers/i2c_map.h>

/* Creates the threads and queues of all examples: once, before any of them starts. prio: priority of the threads. KW_OK
 * or the error of kw_thread_create(). Boot or thread.
 * 예제를 시작하기 전에 한 번 호출해 모든 예제의 스레드와 큐를 만든다. prio는 스레드 우선순위다. KW_OK 또는
 * kw_thread_create()의 오류를 반환한다. 부팅 중이나 스레드에서 쓴다. */
int  examples_init(uint8_t prio);

/* The device: four functions of it on 0x48, the last of them on the alert address 0x0C as well.
 *   registers   0x00 identity, 0x02 limit, 0x04 status, 0x10 to 0x1F calibration, 0x20 control, all without a function of ours;
 *               0x30 | LEN | PARA[2] | DATA[LEN - 2] goes to a thread as a whole
 *   vendor      0x5A | key[4]: refused at the first wrong byte. 0x40 | op | arguments | block | CRC: op says how many arguments
 *               follow, and the last of them how long the block is
 *   download    0xD0 | size[4], 0xD1 | number | data ..., 0xD2: a state over many frames, and pages that a thread programs
 *               while the clock is held
 *   queue       a read without a sub-address gives the next events, another answer every time; on 0x0C it says who has called
 * 장치에는 0x48에서 쓰는 기능이 4개 있다. 마지막 기능은 경고 주소 0x0C에서도 쓴다. 레지스터는 0x00 식별 정보, 0x02 한도, 0x04
 * 상태, 0x10~0x1F 보정, 0x20 제어로 자체 함수 없이 동작한다. 0x30 | LEN | PARA[2] | DATA[LEN - 2]는 통째로 스레드로 보낸다.
 * 벤더 명령 0x5A | key[4]는 처음 틀린 바이트에서 거부한다. 0x40 | op | 인자 | 블록 | CRC에서 op는 뒤따르는 인자 수를, 마지막
 * 인자는 블록 길이를 나타낸다. 다운로드는 0xD0 | size[4], 0xD1 | 번호 | 데이터 ..., 0xD2 순이다. 여러 프레임에 걸쳐 상태를
 * 유지하고 클록을 잡아 둔 동안 스레드가 페이지를 프로그램한다. 큐는 하위 주소 없이 읽으면 다음 이벤트들을 매번 다르게 반환하며
 * 0x0C에서는 누가 호출했는지 알린다. */
int  device_start(const struct kw_device *bus);
void device_stop(void);
void device_set_status(uint16_t v);     /* a thread changes a value of 2 bytes in one piece
                                         * 스레드가 2바이트 값을 한 번에 바꾼다. */
void device_event(uint8_t e);           /* a thread puts an event (not 0) into the queue and raises the alert. One thread
                                         * 스레드 하나가 0이 아닌 이벤트를 큐에 넣고 경고를 보낸다. */
/* A sub-address for a while: a thread waits up to `timeout` ticks for a write to 0x80, which is in no table. Returns the
 * byte, or the error of kw_sem_take(). Thread.
 * 임시 하위 주소다. 스레드가 표에 없는 0x80으로 쓰기가 올 때까지 최대 `timeout` tick을 기다린다. 받은 바이트나 kw_sem_take()의
 * 오류를 반환한다. 스레드에서 쓴다. */
int  device_wait(uint32_t timeout);

/* 4 KiB behind sub-addresses of 2 bytes, on 0x50: straight into the memory, with one event for a write however long.
 * 0x50에서 2바이트 하위 주소로 4 KiB 메모리에 직접 접근한다. 쓰기 길이와 관계없이 쓰기당 이벤트 하나가 발생한다. */
int  buffer_start(const struct kw_device *bus);
void buffer_stop(void);

/* Frames [command][count][data ...][sum] that start and stop a thread or give it a job, on 0x60, and an emergency
 * command that acts inside the interrupt handler before its byte is acknowledged.
 * 0x60의 [명령][개수][데이터 ...][합] 프레임으로 스레드를 시작하거나 정지하거나 작업을 준다. 긴급 명령은 그 바이트에 ACK를
 * 보내기 전에 인터럽트 핸들러 안에서 동작한다. */
int  control_start(const struct kw_device *bus);
void control_stop(void);

/* 8 channels of 16 bytes that a thread measures while the clock is held, on 0x61.
 * 0x61에서 클록을 잡아 둔 동안 스레드가 각 16바이트인 채널 8개를 측정한다. */
int  meter_start(const struct kw_device *bus);
void meter_stop(void);

/* No frames at all: a stream of bytes on 0x62, read by a handler of the target role into a ring.
 * 프레임 없이 0x62에 바이트 스트림을 보내고 타깃 역할의 핸들러가 링으로 읽어 들인다. */
int  stream_start(const struct kw_device *bus);
void stream_stop(void);

#define IMAGE_MAX 256u                  /* bytes of a download / 다운로드 바이트 수 */

/* What has happened, for a test or a debugger.
 * 테스트나 디버거에서 확인할 동작 기록 */
struct examples_seen {
    uint32_t limits, ctrl, commands, command_sum;   /* registers: events that a thread has got; bytes of the commands
                                                     * 레지스터에서 스레드가 받은 이벤트와 명령의 바이트 수 */
    uint32_t vendor, vendor_op, vendor_block;       /* vendor commands done; the last one / 처리한 벤더 명령과 마지막 명령 */
    uint32_t pages, images;             /* download / 다운로드 */
    uint32_t buffers;                   /* buffer: writes / 버퍼 쓰기 횟수 */
    uint32_t work, jobs, job_sum;       /* control: rounds of the worker, jobs done, sum of their bytes
                                         * 제어 작업자의 반복 횟수, 완료한 작업 수와 해당 바이트의 합 */
    uint32_t emergencies;
    uint32_t measured, late;            /* meter: answers in time, answers that came too late
                                         * 계량기에서 제때 온 응답과 늦게 온 응답 */
    uint32_t bytes, frames, lost;       /* stream / 스트림 */
};
extern volatile struct examples_seen seen;
extern uint16_t dev_limit;
extern uint8_t  dev_ctrl, dev_cal[16];
extern volatile uint8_t dev_unlocked;
extern uint8_t  dl_image[IMAGE_MAX];    /* stands for the flash / 플래시를 대신한다. */
extern uint8_t  buffer_mem[4096];
extern uint16_t control_speed;
extern volatile uint32_t outputs;       /* stands for the register that switches the outputs of the product
                                         * 제품의 출력을 전환하는 레지스터를 대신한다. */
extern struct kw_i2c_port dev_port, alert_port, buffer_port, control_port, meter_port;

#endif /* I2C_EXAMPLES_H / I2C_EXAMPLES_H 끝 */
