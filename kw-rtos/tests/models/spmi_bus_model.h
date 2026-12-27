/* Behavioural model of an SPMI bus with up to 16 slaves, at the level of whole sequences. It has no registers on the system
 * bus: it hangs on the model of a controller, which hands it one sequence after the other.
 *
 * A slave takes a write only if every frame of it had the right parity. A slave of version 2.0 acknowledges what it has
 * taken; one of version 1.0 never drives the bit. In a sequence to a group the bit has the opposite sense: a member that saw
 * an error drives it. In SHUTDOWN a slave hears nothing but WAKEUP.
 * 슬레이브를 최대 16개 연결할 수 있는 SPMI 버스의 시퀀스 단위 동작 모델이다. 시스템 버스에 레지스터가 없으며 컨트롤러 모델에
 * 연결돼 시퀀스를 하나씩 받는다. 모든 프레임의 패리티가 맞아야 슬레이브가 쓰기를 받는다. 버전 2.0 슬레이브는 받은 내용에 ACK를
 * 보내고 버전 1.0은 해당 비트를 구동하지 않는다. 그룹 대상 시퀀스에서는 비트의 의미가 반대라서 오류를 본 멤버가 구동한다.
 * SHUTDOWN 상태에서는 WAKEUP만 받는다. */
#ifndef SPMI_BUS_MODEL_H
#define SPMI_BUS_MODEL_H

#include <stdint.h>
#include "kw_sim_model.h"

#define SPMI_SLAVES 16u
#define SPMI_CELLS  96u
#define SPMI_TRACE  32u

enum spmi_power { SPMI_ACTIVE, SPMI_SLEEP, SPMI_SHUTDOWN };

struct spmi_slave {
    uint8_t  present, id;
    uint8_t  v1;                        /* version 1.0: no ACK bit / 버전 1.0에는 ACK 비트가 없다. */
    uint8_t  rejects;                   /* refuses every write / 모든 쓰기를 거부한다. */
    uint8_t  power;                     /* enum spmi_power / enum spmi_power 전원 상태 */
    uint16_t groups;                    /* bit n: member of group n / 비트 n은 그룹 n의 멤버임을 뜻한다. */
    uint32_t ncells;                    /* registers that have ever been written or given a value; the others are 0
                                         * 한 번이라도 쓰거나 값을 지정한 레지스터다. 나머지는 0이다. */
    struct { uint16_t addr; uint8_t val, reset, ro; } cell[SPMI_CELLS];     /* ro: bits that a write does not change
         * ro는 써도 바뀌지 않는 비트다. */
};

/* One sequence as the controller sends it.
 * 컨트롤러가 보내는 그대로의 시퀀스 하나 */
struct spmi_seq {
    uint8_t  id, group;                 /* group: id is that of a group / group이면 id는 그룹의 ID다. */
    uint8_t  cmd;                       /* the command byte on the wire / 신호선에 실린 명령 바이트 */
    uint16_t addr;                      /* of the extended and long forms / 확장 형식과 긴 형식의 값 */
    uint8_t  out[16];
};
struct spmi_answer {
    uint8_t  in[16];
    uint8_t  read_error;                /* a read whose data had wrong parity, or that nobody has answered
                                         * 데이터 패리티가 틀렸거나 아무도 응답하지 않은 읽기 */
    uint8_t  ack;                       /* the ACK bit of a write or a command / 쓰기 또는 명령의 ACK 비트 */
};
struct spmi_trace {
    uint8_t  cmd, id, group, len;       /* len: data bytes / len은 데이터 바이트 수다. */
    uint16_t addr;
    uint8_t  data[16];
    uint8_t  ok;                        /* data came back, or the ACK bit was set / 데이터가 돌아왔거나 ACK 비트가 설정됐다. */
};

struct spmi_bus_model {
    const struct kw_sim_env *env;
    struct spmi_slave slave[SPMI_SLAVES];
    uint32_t parity_at;                 /* the next sequence has a parity error in this frame, counted from 1: command,
                                         * address (none, one or two), data. 0: none
                                         * 다음 시퀀스의 지정된 프레임에서 패리티 오류가 난다. 명령, 주소(없음, 하나 또는 둘),
                                         * 데이터 순으로 1부터 센다. 0이면 오류가 없다. */
    uint32_t parity_after;              /* sequences that pass without it before / 그 전에 오류 없이 통과할 시퀀스 수 */
    uint32_t count;                     /* sequences so far / 지금까지의 시퀀스 수 */
    struct spmi_trace trace[SPMI_TRACE];    /* the last ones: sequence n is trace[n % SPMI_TRACE]
                                             * 최근 시퀀스를 저장한다. 시퀀스 n은 trace[n % SPMI_TRACE]에 있다. */
};
extern const struct kw_sim_model_desc spmi_bus_model_desc;  /* neither registers nor a tick / 레지스터도 틱도 없다. */
/* A bus without slaves. cfg is not used.
 * 슬레이브가 없는 버스다. cfg는 쓰지 않는다. */
void spmi_bus_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Adds a slave: v1: version 1.0; groups: bit n = member of group n. Returns it.
 * 슬레이브를 추가하고 반환한다. v1이면 버전 1.0이다. groups의 비트 n은 그룹 n에 속함을 뜻한다. */
struct spmi_slave *spmi_bus_model_add(struct spmi_bus_model *b, uint8_t id, int v1, uint16_t groups);
/* Gives a register its reset value and its read-only bits.
 * 레지스터에 리셋값과 읽기 전용 비트를 지정한다. */
void spmi_slave_define(struct spmi_slave *s, uint16_t addr, uint8_t reset, uint8_t ro);
/* The value of a register.
 * 레지스터 값 */
uint8_t spmi_slave_reg(const struct spmi_slave *s, uint16_t addr);

/* For the model of a controller: runs one sequence.
 * 컨트롤러 모델에서 시퀀스 하나를 실행한다. */
void spmi_bus_model_run(struct spmi_bus_model *b, const struct spmi_seq *seq, struct spmi_answer *answer);
/* Frames of a sequence with this command byte, for its duration.
 * 이 명령 바이트를 쓰는 시퀀스의 소요 시간 계산용 프레임 수 */
uint32_t spmi_bus_model_frames(uint8_t cmd);

#endif /* SPMI_BUS_MODEL_H / SPMI_BUS_MODEL_H 헤더 가드 */
