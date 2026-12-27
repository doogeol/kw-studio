/* Behavioural model of a SYNTHETIC peripheral that raises DMA requests, "kw,sim-dmadev": a receive and a transmit FIFO
 * behind one data register, as a UART or an SPI controller has them. It is the peripheral of the DMA tests: it reports every
 * access that no request has asked for.
 * DMA 요청을 발생시키는 모의 주변 장치 "kw,sim-dmadev"의 동작 모델이다. UART나 SPI 컨트롤러처럼 데이터 레지스터 하나 뒤에 수신
 * FIFO와 송신 FIFO가 있다. DMA 테스트의 주변 장치로서 요청 없이 이루어진 모든 접근을 보고한다. */
#ifndef DMADEV_MODEL_H
#define DMADEV_MODEL_H

#include "kw_sim_model.h"

#define DMADEV_DATA     0x00u       /* FIFO, accesses of one unit: a read takes from the receive FIFO, a write adds to the transmit
                                     * FIFO
                                     * FIFO에는 한 단위씩 접근한다. 읽으면 수신 FIFO에서 꺼내고 쓰면 송신 FIFO에 넣는다. */
#define DMADEV_CTRL     0x04u       /* RW 32, reset value 0 but for the threshold / RW 32. 임계값을 제외하면 리셋값은 0이다. */
#define DMADEV_CTRL_RX_REQ      0x01u           /* raise requests for the receive FIFO / 수신 FIFO에 대한 요청을 발생시킨다. */
#define DMADEV_CTRL_TX_REQ      0x02u           /* raise requests for the transmit FIFO / 송신 FIFO에 대한 요청을 발생시킨다. */
#define DMADEV_CTRL_THRESHOLD   0xFF00u         /* units of one burst request, 1 to the depth of the FIFO
                                                 * 버스트 요청 한 건의 단위 수로 1부터 FIFO 깊이까지다. */
#define DMADEV_STATUS   0x08u       /* 32, write 1 to clear; the interrupt line is high while a bit is set
                                     * 32비트이며 1을 써서 지운다. 비트가 설정된 동안 인터럽트 라인은 High다. */
#define DMADEV_STATUS_ERR       0x01u           /* the peripheral has seen an error: dmadev_error()
                                                 * 주변 장치가 오류를 감지했다. dmadev_error()를 참고한다. */
#define DMADEV_SIZE     0x10u       /* bytes of the register block / 레지스터 블록의 바이트 수 */

#define DMADEV_DEPTH_MAX 128u       /* units in each FIFO at the most / 각 FIFO의 최대 단위 수 */

/*
 * Request lines. Each direction drives a pair of levels: line n = "a whole burst can be served", line n + 1 = "one unit can
 * be served". Receive: at least threshold units, at least one unit in the FIFO; transmit: the same of the free places.
 * They follow every access and every call below at once.
 * 요청 라인이다. 방향마다 두 신호 레벨을 구동한다. 라인 n은 버스트 전체를 처리할 수 있다는 뜻이고 라인 n + 1은 한 단위를
 * 처리할 수 있다는 뜻이다. 수신은 FIFO에 각각 임계값 이상 또는 한 단위 이상 있을 때, 송신은 빈자리가 그만큼 있을 때
 * 활성화한다. 접근하거나 아래 함수를 호출할 때마다 즉시 반영한다. */
struct dmadev_fifo {
    uint32_t unit[DMADEV_DEPTH_MAX];
    uint32_t first, fill;           /* units / units 설정 */
    uint32_t line;                  /* first of its two request lines / 두 요청 라인 중 첫 번째 */
    uint8_t  on;
};
struct dmadev_model {
    const struct kw_sim_env *env;
    struct dmadev_fifo rx, tx;
    uint32_t width, depth, threshold;       /* bytes of a unit; units; units / 단위당 바이트 수, 단위 수, 단위 수 */
    uint32_t irq, status;
    uint32_t reads, writes, unpaced;
    uint8_t  singles;
};

/* Power-on state. cfg->param: [0] bytes of a unit (1, 2, 4), [1] depth of each FIFO in units, [2] threshold in units, [3] and
 * [4] the first request line of the receive and of the transmit direction; cfg->irq[0]: interrupt line.
 * 전원을 켠 초기 상태다. cfg->param[0]은 단위당 바이트 수(1, 2, 4), [1]은 각 FIFO의 깊이(단위 수), [2]는 임계값(단위 수),
 * [3]과 [4]는 수신과 송신의 첫 요청 라인이다. cfg->irq[0]은 인터럽트 라인이다. */
void dmadev_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_ops dmadev_model_ops;
extern const struct kw_sim_model_desc dmadev_model_desc;

/* For the test, which stands for the world behind the peripheral. `m`: struct dmadev_model.
 * 주변 장치 반대편을 대신하는 테스트용이다. m은 struct dmadev_model이다. */

/* Another unit, depth and threshold, as if the peripheral had been built so: both FIFOs are emptied, the counters stay.
 * 주변 장치가 처음부터 다른 사양으로 만들어진 것처럼 단위와 깊이, 임계값을 바꾼다. 두 FIFO는 비우고 카운터는 유지한다. */
void dmadev_shape(struct dmadev_model *m, uint32_t width, uint32_t depth, uint32_t threshold);
/* Data arrive: `units` units from data, least significant byte first. Returns how many had room.
 * 데이터가 도착한다. data에서 units개 단위를 최하위 바이트부터 넣는다. 공간이 있어 넣은 단위 수를 반환한다. */
uint32_t dmadev_feed(struct dmadev_model *m, const void *data, uint32_t units);
/* Data leave: at most max_units units of the transmit FIFO go to buf. Returns their number.
 * 데이터가 나간다. 송신 FIFO에서 최대 max_units개 단위를 buf로 옮긴다. 옮긴 단위 수를 반환한다. */
uint32_t dmadev_drain(struct dmadev_model *m, void *buf, uint32_t max_units);
/* Switches the requests on or off, as a driver does with DMADEV_CTRL.
 * 드라이버가 DMADEV_CTRL로 하듯 요청을 켜거나 끈다. */
void dmadev_requests(struct dmadev_model *m, int rx_on, int tx_on);
/* 0: a peripheral that never raises the request for one unit. 1, as after the init: it does.
 * 0이면 주변 장치가 한 단위 요청을 전혀 발생시키지 않는다. 초기화 직후처럼 1이면 발생시킨다. */
void dmadev_singles(struct dmadev_model *m, int on);
/* The peripheral reports an error of its own: DMADEV_STATUS_ERR.
 * 주변 장치 자체의 오류를 DMADEV_STATUS_ERR로 보고한다. */
void dmadev_error(struct dmadev_model *m);
/* Units since the init.
 * 초기화 이후의 단위 수 */
enum dmadev_what {
    DMADEV_READS,                   /* taken from the receive FIFO through the register / 레지스터를 통해 수신 FIFO에서 꺼낸 수 */
    DMADEV_WRITES,                  /* added to the transmit FIFO through the register / 레지스터를 통해 송신 FIFO에 넣은 수 */
    DMADEV_UNPACED                  /* accesses that found the FIFO empty or full: moved without a request. Each is a violation
                                     * FIFO가 비었거나 가득 찼을 때의 접근 횟수다. 요청 없이 옮긴 것이므로 매번 위반이다. */
};
uint32_t dmadev_count(const struct dmadev_model *m, enum dmadev_what what);

#endif /* DMADEV_MODEL_H / DMADEV_MODEL_H 헤더 가드 */
