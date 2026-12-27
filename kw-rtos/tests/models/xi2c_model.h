/* Behavioural model of the invented I2C controller "kw,placeholder-i2c" and of the bus behind it.
 *
 * The bus has up to four targets (struct i2c_target) and one more controller, which the test drives: it holds the bus,
 * wins it, or talks to the target role of the IP. Commands last as long as CLKDIV says. The model reports as a violation
 * what the IP or the I2C bus does not allow: a command while one is running, a START on the bus of another controller, a
 * STOP behind a byte that was answered with ACK, a clock line let go before the byte to send is there, and so on.
 * 가상 I2C 컨트롤러 "kw,placeholder-i2c"와 그 뒤의 버스 동작 모델이다. 버스에는 최대 네 개의 타깃(struct i2c_target)과
 * 테스트가 구동하는 컨트롤러 하나가 더 있다. 이 컨트롤러는 버스를 점유하거나 중재에서 이기거나 IP의 타깃 기능과 통신한다.
 * 명령은 CLKDIV에 지정된 시간만큼 걸린다. IP나 I2C 버스가 허용하지 않는 동작은 모델이 위반으로 보고한다. 명령 실행 중 다른
 * 명령을 내리거나 다른 컨트롤러가 점유한 버스에 START를 보내는 경우, ACK로 응답한 바이트 뒤에 STOP을 보내거나 보낼 바이트가
 * 준비되기 전에 클록 라인을 놓는 경우 등이 해당한다. */
#ifndef XI2C_MODEL_H
#define XI2C_MODEL_H

#include "kw_regfile.h"

/* One target on the bus: the first member of its model, which the bus calls.
 * 버스의 타깃 하나다. 버스가 호출하는 모델의 첫 번째 멤버다. */
struct i2c_target {
    int     (*start)(struct i2c_target *t, uint8_t addr, int read); /* START or repeated START with this 7-bit address.
                                                                     * 1 = the target takes it (ACK), 0 = it is not meant
         * 이 7비트 주소로 START 또는 반복 START를 보낸다. 1이면 타깃이 수락했고(ACK) 0이면 해당 타깃의 주소가 아니다. */
    int     (*write)(struct i2c_target *t, uint8_t byte);           /* 1 = ACK, 0 = NACK / 1이면 ACK, 0이면 NACK이다. */
    uint8_t (*read)(struct i2c_target *t);                          /* the next byte of the target / 타깃의 다음 바이트 */
    void    (*stop)(struct i2c_target *t);                          /* STOP / STOP 신호 */
    uint32_t stretch_us;                                            /* it holds SCL this long in every byte
         * 바이트마다 이 시간만큼 SCL을 잡아 둔다. */
};

enum xi2c_model_ext { XI2C_EXT_NONE, XI2C_EXT_START, XI2C_EXT_WRITE, XI2C_EXT_READ, XI2C_EXT_STOP, XI2C_EXT_ERROR };

struct xi2c_model {
    const struct kw_sim_env *env;
    struct kw_regfile regs;
    uint32_t val[11];
    uint32_t line, clk_hz;
    struct i2c_target *target[4];
    /* the engine
     * 명령 처리 엔진 */
    uint32_t cmd;                       /* running command, 0: none / 실행 중인 명령이다. 0이면 없다. */
    uint64_t done_ns;
    uint32_t bytes;                     /* sent or received since the last START that was not a repeated one
                                         * 반복 START를 제외하고 마지막 START 이후 보내거나 받은 양 */
    uint8_t nack, reading, last_acked;  /* last_acked: a byte was read and answered with ACK
                                         * last_acked는 바이트를 읽고 ACK로 응답했음을 뜻한다. */
    uint8_t aborted;                    /* since the last START or STOP / 마지막 START 또는 STOP 이후 */
    /* the bus
     * 버스 */
    uint8_t owner;                      /* 0 free, 1 the IP, 2 the other controller
                                         * 0은 유휴, 1은 IP, 2는 다른 컨트롤러가 점유한 상태다. */
    uint8_t busy;                       /* between START and STOP / START와 STOP 사이 */
    uint8_t seen_busy;                  /* what the last read of STATUS has said about it
                                         * 마지막 STATUS 읽기에서 이 값이 어떻게 표시됐는지 나타낸다. */
    struct i2c_target *selected;
    uint64_t scl_until_ns;              /* somebody holds SCL low until then / 이 시점까지 누군가 SCL을 Low로 유지한다. */
    uint32_t sda_pulses;                /* clock pulses until a target lets go of SDA; ~0: never
                                         * 타깃이 SDA를 놓을 때까지의 클록 펄스 수다. ~0이면 놓지 않는다. */
    /* faults to come
     * 앞으로 발생할 결함 */
    uint32_t arb_at, hold_at, hold_us;  /* arb_at, hold_at: byte number + 1, 0: none
                                         * arb_at과 hold_at은 바이트 번호에 1을 더한 값이다. 0이면 없다. */
    /* target role
     * 타깃 역할 */
    uint8_t matched;                    /* an exchange with us is running / 이쪽과 통신 중이다. */
    uint8_t t_read, t_addr, t_rx, t_tx, t_ack;
    uint8_t t_loaded;                   /* TDATA holds a byte that was not sent / TDATA에 아직 보내지 않은 바이트가 있다. */
    uint32_t t_info;                    /* T_RSA, T_GC, slot and address of T_ADDR; T_DROP
                                         * T_ADDR의 T_RSA, T_GC, slot, 주소와 T_DROP */
    uint32_t late_us;                   /* the other controller does not wait for the clock line longer than this; 0: for ever
                                         * 다른 컨트롤러는 이 시간까지만 클록 라인을 기다린다. 0이면 무기한 기다린다. */
    uint64_t ext_ns;                    /* its command waits since then / 이 시점부터 해당 명령이 대기 중이다. */
    uint8_t prefetch;                   /* the next byte is asked for before the one that goes out is acknowledged
                                         * 나가는 바이트의 확인 응답을 받기 전에 다음 바이트를 요청한다. */
    uint8_t auto_ack;                   /* the own address is acknowledged whatever TACK says
                                         * TACK 값에 관계없이 자체 주소에 ACK를 보낸다. */
    uint8_t wake;                       /* output: the wake-up request of the chip / 출력은 칩의 깨우기 요청이다. */
    uint32_t ext, ext_arg, ext_begun;   /* the command of the other controller / 다른 컨트롤러의 명령 */
    int ext_result;
    /* what the test looks at
     * 테스트가 확인하는 값 */
    uint32_t starts, stops, aborts;
    uint64_t stop_us;                   /* time of the last STOP command / 마지막 STOP 명령의 시각 */
    uint32_t log_len;
    char log[2048];
};
extern const struct kw_sim_model_ops xi2c_model_ops;
extern const struct kw_sim_model_desc xi2c_model_desc;
/* Power-on state. cfg->irq[0]: interrupt line; cfg->param[0]: input clock in Hz; cfg->link[]: up to two targets.
 * 전원을 켠 초기 상태다. cfg->irq[0]은 인터럽트 라인, cfg->param[0]은 입력 클록 주파수(Hz), cfg->link[]는 최대 두 개의
 * 타깃이다. */
void xi2c_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Puts one more target on the bus.
 * 버스에 타깃 하나를 추가한다. */
void xi2c_model_attach(struct xi2c_model *m, struct i2c_target *t);

/* What went over the wires since the last clear, as text: "S" START, "R" repeated START, two hexadecimal digits per byte
 * with "+" for ACK and "-" for NACK, "P" STOP, "A" arbitration lost, "!" ABORT, "C" nine clock pulses.
 * 마지막 초기화 이후 신호선에서 오간 내용을 텍스트로 나타낸다. "S"는 START, "R"은 반복 START다. 바이트마다 16진수 두 자리와
 * 함께 ACK는 "+", NACK는 "-"로 표시한다. "P"는 STOP, "A"는 중재 패배, "!"는 ABORT, "C"는 클록 펄스 아홉 개다. */
const char *xi2c_model_log(const struct xi2c_model *m);
void xi2c_model_log_clear(struct xi2c_model *m);
/* One period of SCL in nanoseconds.
 * SCL 한 주기의 길이(나노초) */
uint32_t xi2c_model_scl_ns(const struct xi2c_model *m);

/* Faults. Byte 0 is the address byte behind the START; those behind a repeated START count, too.
 * 결함 설정이다. 바이트 0은 START 뒤의 주소 바이트다. 반복 START 뒤의 바이트도 센다. */
void xi2c_model_lose_at(struct xi2c_model *m, uint32_t byte);           /* another controller wins the bus in this byte
     * 이 바이트에서 다른 컨트롤러가 버스 중재에서 이긴다. */
void xi2c_model_hold_at(struct xi2c_model *m, uint32_t byte, uint32_t us);  /* SCL is held low from this byte on
     * 이 바이트부터 SCL을 Low로 유지한다. */
void xi2c_model_hold_scl(struct xi2c_model *m, uint32_t us);            /* from now on; 0: let go; ~0: for ever
     * 지금부터 적용한다. 0이면 놓고 ~0이면 계속 잡는다. */
void xi2c_model_hold_sda(struct xi2c_model *m, uint32_t pulses);        /* a target holds SDA; ~0: for ever, 0: let go
     * 타깃이 SDA를 잡아 둔다. ~0이면 계속 잡고 0이면 놓는다. */
void xi2c_model_bus_busy(struct xi2c_model *m, int busy);               /* another controller has the bus, or leaves it
     * 다른 컨트롤러가 버스를 점유하거나 놓는다. */
void xi2c_model_kill(void *model);      /* power is gone: reads give all ones, writes are ignored
                                         * 전원이 끊겼다. 읽으면 모든 비트가 1이고 쓰기는 무시된다. */
void xi2c_model_freeze(void *model);    /* stuck: nothing changes any more / 멈춘 상태에서는 더 이상 아무것도 바뀌지 않는다. */

/* The other controller talks to the target role. A command begins here and is done in a tick of the model; it waits as long
 * as the IP holds SCL, for late_us at most: then the byte is lost, which the IP sees as an error of the bus. arg: START:
 * address << 1 | read; WRITE: the byte; READ: 1 = answer with ACK. ERROR: START or STOP inside a byte, also while the IP holds
 * SCL. One at a time, but ERROR may take the place of one that waits. A START waits for a free
 * bus; one that begins while the engine of the IP sends its first address wins the bus.
 * 다른 컨트롤러가 타깃 역할의 IP와 통신한다. 명령은 여기서 시작해 모델의 틱에서 끝난다. IP가 SCL을 잡고 있는 동안 최대
 * late_us까지 기다린다. 시간이 지나면 바이트가 유실되고 IP는 이를 버스 오류로 인식한다. arg는 START일 때 address << 1 | read,
 * WRITE이면 보낼 바이트, READ이면 1이 ACK로 응답하라는 뜻이다. ERROR는 바이트 도중 START 또는 STOP이 들어온 경우로 IP가 SCL을
 * 잡고 있을 때도 해당한다. 한 번에 명령 하나만 처리하지만 ERROR는 대기 중인 명령을 대체할 수 있다. START는 버스가 빌 때까지
 * 기다린다. IP의 엔진이 첫 주소를 보내는 동안 시작한 START는 버스 중재에서 이긴다. */
void xi2c_model_ext_begin(struct xi2c_model *m, enum xi2c_model_ext what, uint32_t arg);
/* 1 when it is done: *result is 1 for ACK and 0 for NACK, for READ the byte.
 * 끝났으면 1이다. *result는 ACK이면 1, NACK이면 0이며 READ에서는 읽은 바이트다. */
int  xi2c_model_ext_done(const struct xi2c_model *m, int *result);

#endif /* XI2C_MODEL_H / XI2C_MODEL_H 헤더 가드 */
