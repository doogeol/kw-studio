/* Behavioural model of the Arm PrimeCell DMA controllers PL080 and PL081, written from their technical reference manuals: the
 * registers, the three kinds of transfer under the flow control of the controller, list items, and the two interrupt requests.
 * It reports what the manuals forbid; what they leave open is a knob. Not modelled, and a violation when a driver asks for it:
 * flow control by a peripheral, transfers between two peripherals, Halt, Lock, software requests, the test registers, different
 * widths or bursts on the two sides.
 * 기술 참조 설명서를 바탕으로 만든 Arm PrimeCell DMA 컨트롤러 PL080과 PL081의 동작 모델이다. 레지스터와 컨트롤러가 흐름을
 * 제어하는 세 가지 전송, 목록 항목, 두 인터럽트 요청을 모델링한다. 설명서에서 금지한 동작은 보고하고 명시되지 않은 동작은
 * 설정할 수 있다. 주변 장치의 흐름 제어, 두 주변 장치 사이의 전송, Halt, Lock, 소프트웨어 요청, 테스트 레지스터, 양쪽의 폭이나
 * 버스트가 다른 경우는 모델링하지 않으며 드라이버가 요청하면 위반이다. */
#ifndef PL080_MODEL_H
#define PL080_MODEL_H

#include "kw_sim_model.h"

#define PL080_MODEL_SIZE        0x1000u     /* bytes of the register block / 레지스터 블록의 바이트 수 */
#define PL080_MODEL_CHANNELS    8u          /* at the most / 최대 개수 */
#define PL080_MODEL_FIFO        4u          /* units in the FIFO of a channel / 채널 FIFO의 단위 수 */
#define PL080_MODEL_LINES       16u         /* request lines / 요청 라인 */

struct pl080_model_chan {
    uint32_t src, dst, lli;         /* registers; src and dst advance / 레지스터다. src와 dst는 전송하면서 증가한다. */
    uint32_t ctrl, cfg;             /* Control without the count, Configuration without the bit Active
                                     * 개수를 뺀 Control과 Active 비트를 뺀 Configuration */
    uint32_t run;                   /* Configuration as it was at the start: the channel works by it until it is off
                                     * 시작 시점의 Configuration이다. 채널은 꺼질 때까지 이 설정으로 동작한다. */
    uint32_t left, unread;          /* units of the present block that are not written, not read yet
                                     * 현재 블록에서 아직 쓰지 않은 단위 수와 아직 읽지 않은 단위 수 */
    uint32_t burst;                 /* units that the request in service still covers
                                     * 처리 중인 요청으로 더 옮길 수 있는 단위 수 */
    uint8_t  fifo[PL080_MODEL_FIFO][4];
    uint32_t fill;                  /* units in the FIFO, the oldest one first / FIFO의 단위를 오래된 순서로 저장한다. */
    uint32_t wait;                  /* ended: register accesses, aborting: ticks until the next thing happens
                                     * 다음 동작까지 남은 양이다. ended는 레지스터 접근 횟수, aborting은 틱 수로 센다. */
    uint8_t  on;                    /* bit of DMACEnbldChns / DMACEnbldChns의 비트 */
    uint8_t  ended;                 /* the terminal count of the block is given; next: the next item, or off
                                     * 블록의 terminal count 신호를 보냈다. 다음은 다음 항목 처리 또는 채널 끄기다. */
    uint8_t  aborting;              /* E = 0 has been written, `on` is still 1 / E = 0을 썼지만 on은 아직 1이다. */
    uint8_t  written;               /* registers that have been written since the last start, one bit each
                                     * 마지막 시작 이후 쓴 레지스터마다 한 비트씩 설정한다. */
};
struct pl080_model {
    const struct kw_sim_env *env;
    struct pl080_model_chan ch[PL080_MODEL_CHANNELS];
    uint32_t irq[3], req_first, nchan, id;
    uint32_t raw_tc, raw_err, config, sync;
    uint32_t echo;                  /* what the channel register that the last access has written held before, else 0
                                     * 마지막 접근에서 쓴 채널 레지스터의 쓰기 전 값이다. 그 외에는 0이다. */
    uint32_t knob[8], count[8];
};

/* Power-on state.
 * cfg->irq: [0] the combined line, [1] terminal count, [2] error; 0: not wired.
 * cfg->param: [0] 0x80 PL080, 0x81 PL081; [1] first request line: request r drives level first + 2 r = "a whole burst can be
 * served" and level first + 2 r + 1 = "one unit can be served"; [2] PeriphID2, 0: 0x14; [3] PeriphID3, 0: 0x0A of a PL080, 0x00
 * of a PL081: number of channels in bits 2:0, bit 3 = two bus masters.
 * 전원을 켠 초기 상태다. cfg->irq[0]은 통합 라인, [1]은 terminal count, [2]는 오류 라인이다. 0이면 미연결이다. cfg->param[0]은
 * 0x80이면 PL080, 0x81이면 PL081이다. [1]은 첫 요청 라인이다. 요청 r은 first + 2 r 레벨로 버스트 전체 처리 가능 여부를, first
 * + 2 r + 1 레벨로 한 단위 처리 가능 여부를 알린다. [2]는 PeriphID2이며 0이면 0x14다. [3]은 PeriphID3이며 0이면 PL080은 0x0A,
 * PL081은 0x00이다. 비트 2:0은 채널 수이고 비트 3은 버스 마스터가 두 개라는 뜻이다. */
void pl080_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_ops pl080_model_ops;
extern const struct kw_sim_model_desc pl080_model_desc;

/* How the hardware behaves where its manual is silent, and what a test wants from it. The value after the init in brackets.
 * 설명서에 명시되지 않은 하드웨어 동작과 테스트가 요청할 동작을 정한다. 괄호 안은 초기화 직후 값이다. */
enum pl080_knob {
    PL080_KNOB_STEP,                /* units that a channel moves in one tick at the most [64]
                                     * 채널 하나가 한 틱에 옮기는 최대 단위 수 [64] */
    PL080_KNOB_BUDGET,              /* units that all channels together may still write; ~0: no limit [~0]
                                     * 전체 채널이 더 쓸 수 있는 단위 수다. ~0이면 제한이 없다 [~0]. */
    PL080_KNOB_DISABLE_DELAY,       /* ticks until a channel is off after E = 0 has been written; the unit on the bus is still
                                     * written then. ~0: the controller ignores that write, now and for channels that wait. Any other
                                     * value ends such channels, too [0]
                                     * E = 0을 쓴 뒤 채널이 꺼질 때까지의 틱 수다. 그때 버스에 있던 단위까지 쓴다. ~0이면 현재
                                     * 채널과 이미 대기하는 채널에서 이 쓰기를 무시한다. 그 외의 값을 쓰면 대기 중인 채널도
                                     * 끝난다 [0]. */
    PL080_KNOB_TC_LEAD,             /* register accesses of the CPU between the terminal count of a block and what follows: the
                                     * next item, or the enabled bit falls. The next tick ends the time, too [0]
                                     * 블록의 terminal count부터 다음 항목 처리 또는 활성화 비트 해제까지 CPU가 레지스터에
                                     * 접근하는 횟수다. 다음 틱이 와도 이 시간이 끝난다 [0]. */
    PL080_KNOB_ERRATUM_756021,      /* 1: a read of a global register right behind a write to a channel register has the bits that
                                     * this register held BEFORE the write in it as well [0]
                                     * 1이면 채널 레지스터에 쓴 직후 전역 레지스터를 읽을 때 해당 채널 레지스터에 쓰기 전에
                                     * 있던 비트도 함께 보인다 [0]. */
    PL080_KNOB_TC_EVERY_BLOCK,      /* 1: a block without the bit I raises the terminal count request, too [0]
                                     * 1이면 I 비트가 없는 블록도 terminal count 요청을 발생시킨다 [0]. */
    PL080_KNOB_SREQ_EARLY           /* 1, erratum 313733: the request for one unit is served while a whole burst is owed [0]
                                     * 1이면 정오표 313733처럼 버스트 전체를 처리해야 할 때 한 단위 요청도 처리한다 [0]. */
};
void pl080_model_set(struct pl080_model *m, enum pl080_knob knob, uint32_t value);

/* What has happened since the init.
 * 초기화 이후 발생한 일 */
enum pl080_count {
    PL080_COUNT_TC_PULSES,          /* terminal count signals to a peripheral / 주변 장치에 보낸 terminal count 신호 */
    PL080_COUNT_E_WRITES,           /* writes of E = 1 to a channel that was on, erratum 756020. Each is a violation, too
                                     * 이미 켜진 채널에 E = 1을 쓴 횟수다. 정오표 756020에 해당하며 매번 위반으로도 기록한다. */
    PL080_COUNT_CORRUPTED,          /* reads that the erratum 756021 has changed / 정오표 756021로 값이 바뀐 읽기 횟수 */
    PL080_COUNT_UNITS,              /* units written / 쓴 단위 수 */
    PL080_COUNT_ITEMS,              /* list items fetched / 가져온 목록 항목 수 */
    PL080_COUNT_PROGRESS            /* grows with everything that happens in a tick / 틱에서 동작이 있을 때마다 증가한다. */
};
uint32_t pl080_model_get(const struct pl080_model *m, enum pl080_count what);

#endif /* PL080_MODEL_H / PL080_MODEL_H 헤더 가드 */
