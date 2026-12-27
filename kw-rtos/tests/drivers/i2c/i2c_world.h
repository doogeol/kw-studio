/* What the two suites of class i2c share: the simulated bus with its chips, the driver of i2c1, the other controller, and
 * the cases that hold on the kernel stand-in (test_i2c.c) and on the real kernel (test_i2c_kernel.c).
 * i2c 클래스의 두 테스트 모음이 공유하는 시뮬레이션 버스와 칩, i2c1 드라이버, 상대 컨트롤러, 커널 대역(test_i2c.c)과 실제
 * 커널(test_i2c_kernel.c) 양쪽에서 실행하는 케이스다. */
#ifndef I2C_WORLD_H
#define I2C_WORLD_H

#include <stdio.h>
#include <string.h>
#include <kw/drivers/i2c.h>
#include <kw/dtcfg/xi2c.h>
#include "devicetree_generated.h"
#include "i2c/xi2c.h"
#include "i2c_regdev_model.h"
#include "simclk.h"
#include "xi2c_model.h"
#include "kw_sim_bus.h"

#if KW_CFG_DRIVER_MODULES
#include <kw/dtcfg/i2cbasic.h>
#endif

#ifdef I2C_ON_KERNEL
#include "kw_test_pool.h"
#else
extern int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#endif

#define BUS     (&kw_dev_i2c0)
#define BUS_CLOCK (((const struct xi2c_cfg *)kw_dev_i2c0.cfg)->res.clk.id)    /* its clock at the controller of simclk.c
     * simclk.c의 컨트롤러에 연결된 해당 클록 */
#define ADDR    0x2Du                                       /* the chip on the bus, which is also the device pmic
                                                             * 버스에 연결된 칩이며 pmic 장치이기도 하다. */
#define OWN     0x42u                                       /* address of the target role / 타깃 역할의 주소 */

extern struct xi2c_model hw;
extern struct i2c_regdev_model chip;
extern uint32_t clockless;                                  /* register accesses of i2c0 while its clock was off
                                                             * 클록이 꺼진 동안 i2c0의 레지스터 접근 횟수 */

static inline struct xi2c_data *i2c0_data(void) { return kw_dev_i2c0.data; }

/* Power-on state of the bus: registers of the chip are 0xA0, 0xA1, ... from 0x10 on. Nothing else runs.
 * 버스를 전원 켠 직후 상태로 만든다. 칩 레지스터는 0x10부터 0xA0, 0xA1, ... 순이다. 그 외에는 아무것도 실행되지 않는다. */
void world_power_on(void);
/* Takes every fault away and clears the wire log; a STOP that is owed stays owed.
 * 오류를 모두 제거하고 전송 로그를 지운다. 아직 보내야 하는 STOP은 그대로 남는다. */
void world_fresh(void);
/* Lets a little time pass: the devices go on and their interrupts are served. Brought by the suite.
 * 시간을 조금 진행시킨다. 장치가 동작하고 인터럽트가 처리된다. 테스트 모음이 제공한다. */
void world_step(void);

/* The other controller. Each returns when it is done: 1 for ACK, 0 for NACK; other_read() the byte. ack: its answer.
 * 상대 컨트롤러의 함수다. 각각 작업을 마치면 ACK는 1, NACK는 0을 반환하며 other_read()는 바이트를 반환한다. ack는 상대의
 * 응답이다. */
int  other_start(uint32_t addr, int read);
int  other_write(uint32_t byte);
int  other_read(int ack);
void other_stop(void);
/* The same as START, WRITE, READ and STOP above, but the caller goes on at once: other_wait() is the end of it. other_begin()
 * with XI2C_EXT_ERROR breaks an exchange off inside a byte, whatever it waits for.
 * 위 START, WRITE, READ, STOP과 같지만 호출자가 바로 진행한다. other_wait()에서 완료를 기다린다. other_begin()에
 * XI2C_EXT_ERROR를 주면 무엇을 기다리든 바이트 도중에 교환을 끊는다. */
void other_begin(enum xi2c_model_ext what, uint32_t arg);
int  other_wait(void);

#if KW_CFG_DRIVER_MODULES
/* The second bus and its loadable driver: at most 8 bytes and 2 messages, no message of length 0, at least 1000 Hz.
 * 두 번째 버스와 로드 가능한 드라이버다. 최대 8바이트와 메시지 2개, 길이 0인 메시지는 금지하며 속도는 최소 1000 Hz다. */
#define BASIC   ((const struct kw_device *)&kw_dev_i2c1)
extern const struct kw_driver i2cbasic_drv;
extern uint32_t i2cbasic_xfers;
#endif

#if KW_CFG_I2C_TARGET
/* A target that keeps a record. It takes and gives one byte at a time.
 * 기록을 남기는 타깃이다. 한 번에 한 바이트씩 주고받는다. */
struct recorder {
    struct kw_i2c_target tgt;       /* made by recorder_init() / recorder_init()이 만든다. */
    char log[128];                  /* "W" "w05" (received) "R" (with the first byte) "r" (next byte asked for); how it ended:
                                     * "P" STOP, "S" repeated START, "E" error, "T" time-out; "!" outside a handler
                                     * "W", "w05"(수신), "R"(첫 바이트 포함), "r"(다음 바이트 요청)을 기록한다. 종료 원인은 "P"
                                     * STOP, "S" 반복 START, "E" 오류, "T" 시간 초과다. "!"는 핸들러 밖에서 실행했다는 뜻이다. */
    uint8_t reply;                  /* next byte to send, counts up / 다음에 보낼 바이트다. 값이 증가한다. */
    uint8_t refuse_start;           /* refuse the address / 주소를 거부한다. */
    uint8_t refuse_at;              /* refuse this received byte, counted from 1; 0: none
                                     * 1부터 세어 이 순번의 수신 바이트를 거부한다. 0이면 거부하지 않는다. */
    uint8_t received;
    uint8_t out, in;                /* the block / 해당 블록 */
    uint16_t count;                 /* x->count of the last END / 마지막 END의 x->count */
};
void recorder_init(struct recorder *r, uint32_t addr);
#endif

/* Runs the cases that both suites have. Device i2c0 is ready.
 * 두 모음에 공통인 케이스를 실행한다. i2c0 장치가 준비된 상태다. */
void i2c_cases(void);

#endif /* I2C_WORLD_H / I2C_WORLD_H 헤더 가드 끝 */
