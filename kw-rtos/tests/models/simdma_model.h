/* Behavioural model of a SYNTHETIC DMA controller, "kw,sim-dma": what the common part of the DMA tests runs on when no
 * driver of a real controller is involved. It has what the class asks of a controller and nothing else.
 * 모의 DMA 컨트롤러 "kw,sim-dma"의 동작 모델이다. 실제 컨트롤러 드라이버가 없을 때 DMA 공통 테스트를 이 모델로 실행한다.
 * 클래스가 컨트롤러에 요구하는 기능만 있다. */
#ifndef SIMDMA_MODEL_H
#define SIMDMA_MODEL_H

#include "kw_sim_model.h"

#define SIMDMA_CHANNELS 8u          /* at the most / 최대 개수 */
#define SIMDMA_BURST    16u         /* units in the FIFO of a channel / 채널 FIFO의 단위 수 */

/* All registers are 32 bits wide.
 * 모든 레지스터는 32비트 폭이다. */
#define SIMDMA_CAPS     0x000u      /* RO: 4:0 channels; 5: 64-bit data bus; 15:8 bit of value b set = bursts of b units; 31:16 bytes per burst
                                     * RO다. 4:0은 채널 수, 5는 64비트 데이터 버스, 15:8은 값 b의 비트가 설정되면 b단위
                                     * 버스트를 지원한다는 뜻이고 31:16은 버스트당 바이트 수다. */
#define SIMDMA_CAPS_CHANNELS    0x1Fu
#define SIMDMA_CAPS_BUS64       0x20u
#define SIMDMA_CONF     0x004u      /* RW / 읽기와 쓰기(RW) */
#define SIMDMA_CONF_ON          0x01u   /* channels run and the line follows DONE | ERR; off only without a running channel
                                         * 채널이 실행되고 라인은 DONE | ERR를 따른다. 실행 중인 채널이 없을 때만 끈다. */
#define SIMDMA_DONE     0x008u      /* write 1 to clear; bit n: channel n has written its last unit, or a round of its ring
                                     * 1을 써서 지운다. 비트 n은 채널 n이 마지막 단위를 썼거나 링을 한 바퀴 돌았다는 뜻이다. */
#define SIMDMA_ERR      0x00Cu      /* write 1 to clear; bit n: bus error, the channel is off
                                     * 1을 써서 지운다. 비트 n은 버스 오류가 나서 채널이 꺼졌다는 뜻이다. */
#define SIMDMA_ACTIVE   0x010u      /* RO; bit n: channel n runs / RO다. 비트 n은 채널 n이 실행 중임을 뜻한다. */
#define SIMDMA_CH(n)    (0x100u + 0x20u * (n))
#define SIMDMA_CH_SRC   0x00u       /* RW: bus address of the first unit; write only while the channel is off
                                     * RW다. 첫 단위의 버스 주소이며 채널이 꺼졌을 때만 쓴다. */
#define SIMDMA_CH_DST   0x04u       /* RW, the same / RW이며 조건은 위와 같다. */
#define SIMDMA_CH_LEFT  0x08u       /* RW, the same; units. Read: units not written yet
                                     * RW이며 조건은 위와 같다. 단위 수를 쓰고 읽으면 아직 쓰지 않은 단위 수가 나온다. */
#define SIMDMA_CH_CTRL  0x0Cu       /* RW, the same / RW이며 조건은 위와 같다. */
#define SIMDMA_CTRL_DIR         0x0003u     /* 0 memory to memory, 1 memory to peripheral, 2 peripheral to memory
                                             * 0은 메모리 간, 1은 메모리에서 주변 장치로, 2는 주변 장치에서 메모리로 전송한다. */
#define SIMDMA_CTRL_WIDTH       0x000Cu     /* log2 of the bytes of a unit / 단위당 바이트 수의 log2 값 */
#define SIMDMA_CTRL_SRC_INC     0x0010u     /* the address advances / 주소가 증가한다. */
#define SIMDMA_CTRL_DST_INC     0x0020u
#define SIMDMA_CTRL_RING        0x0040u     /* starts again at the end / 끝에 이르면 다시 시작한다. */
#define SIMDMA_CTRL_BURST       0x1F00u     /* units of a burst, 1 to SIMDMA_BURST
                                             * 버스트의 단위 수로 1부터 SIMDMA_BURST까지다. */
#define SIMDMA_CTRL_REQ         0xF0000u    /* request of the peripheral: levels first + 2 r (burst), first + 2 r + 1 (unit)
                                             * 주변 장치 요청 레벨은 first + 2 r(버스트)과 first + 2 r + 1(한 단위)이다. */
#define SIMDMA_CH_CMD   0x10u       /* WO / 쓰기 전용(WO) */
#define SIMDMA_CMD_START        0x01u
#define SIMDMA_CMD_ABORT        0x02u       /* drops what is in the FIFO; ACTIVE falls when it is done
                                             * FIFO에 든 내용을 버린다. 다 끝나면 ACTIVE가 내려간다. */
#define SIMDMA_ID       0xFE0u      /* RO: four ID bytes, one per word / RO다. ID 네 바이트가 워드당 하나씩 들어 있다. */
#define SIMDMA_ID_VALUE 0x444D4153u
#define SIMDMA_SIZE     0x1000u

struct simdma_chan {
    uint32_t src, dst, left, ctrl;                  /* registers; src, dst and left advance
                                                     * 레지스터다. src, dst, left는 전송하면서 갱신된다. */
    uint32_t src0, dst0, left0;                     /* what a ring starts again with / 링이 다시 시작할 때의 값 */
    uint8_t  fifo[SIMDMA_BURST * 8u];
    uint32_t fill, next;                            /* units in the FIFO of this burst, written ones included; next one out
                                                     * 이미 쓴 단위까지 포함한 이 버스트의 FIFO 단위 수와 다음에 꺼낼 위치 */
    uint8_t  active, aborting;
};
struct simdma_model {
    const struct kw_sim_env *env;
    struct simdma_chan ch[SIMDMA_CHANNELS];
    uint32_t irq, nchan, bursts, burst_bytes, bus64, req_first;
    uint32_t conf, done, err;
    uint32_t budget;                /* units the model may still write; ~0: no limit
                                     * 모델이 더 쓸 수 있는 단위 수다. ~0이면 제한이 없다. */
    uint64_t progress;              /* grows with everything that happens in a tick / 틱에서 동작이 있을 때마다 증가한다. */
    uint32_t overruns;              /* starts of a running channel / 실행 중인 채널을 시작한 횟수 */
    uint8_t  stuck;                 /* an abort is never confirmed / 중단을 끝내 확인하지 않는다. */
};

/* Power-on state. cfg->irq[0]: the line; cfg->param: [0] channels, [1] bursts and [2] bytes per burst as in CAPS, [3] 1: a
 * data bus of 64 bits, else 32, [4] first request line.
 * 전원을 켠 초기 상태다. cfg->irq[0]은 인터럽트 라인이다. cfg->param[0]은 채널 수이고 [1]과 [2]는 CAPS의 버스트와 버스트당
 * 바이트 수다. [3]이 1이면 데이터 버스가 64비트이고 그 외에는 32비트다. [4]는 첫 요청 라인이다. */
void simdma_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_ops simdma_model_ops;
extern const struct kw_sim_model_desc simdma_model_desc;

/* From now on the model writes at most `units` units, all channels together; ~0: no limit, as after the init.
 * 지금부터 모든 채널을 합쳐 최대 units개 단위까지 쓴다. ~0이면 초기화 직후처럼 제한이 없다. */
void simdma_budget(struct simdma_model *m, uint32_t units);
/* 1: the controller confirms no abort. 0: it does, those that wait included.
 * 1이면 컨트롤러가 중단을 확인하지 않는다. 0이면 이미 대기 중인 중단까지 확인한다. */
void simdma_stuck(struct simdma_model *m, int on);
/* A number that has changed when a tick did something.
 * 틱에서 작업을 수행하면 바뀌는 수 */
uint64_t simdma_progress(const struct simdma_model *m);

#endif /* SIMDMA_MODEL_H / SIMDMA_MODEL_H 헤더 가드 */
