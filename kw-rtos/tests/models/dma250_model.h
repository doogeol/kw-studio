/* Behavioural model of the Arm CoreLink DMA-250, a build without the TrustZone extension, written from its technical
 * reference manual. Where the manual is silent the model is stricter than the hardware may be: what it does not describe is
 * a violation, so that a driver never depends on it.
 *
 * Violations, among others: an access that is not 32 bits wide; a frame of a channel that does not exist; a channel frame
 * before the context memory is set up; a register that is locked while its channel is enabled; a reserved bit written 1;
 * NSEC_STATUS bits 18 and 19 written (they resume or cancel what somebody else has requested); an address that does not
 * advance with any attribute but Device and single transfers.
 *
 * Not modelled: the physical channels, only their arbitration by priority; the shape of bursts; the loss of state in the low
 * power states; the four-phase handshake of a trigger, which here is a level. Not modelled, and a violation when a driver
 * asks for it: command links, software triggers, trigger outputs, GPO, pause, DISABLECMD, CLEARCMD, the requests to all
 * channels, command triggers, peripheral flow control, triggers on both sides, a finite number of restarts.
 * Arm CoreLink DMA-250 기술 참조 설명서를 바탕으로 만든 동작 모델이다. TrustZone 확장이 없는 구성을 쓴다. 설명서에 명시되지
 * 않은 동작에 드라이버가 의존하지 않도록 모두 위반으로 처리하므로 실제 하드웨어보다 엄격할 수 있다. 32비트 폭이 아닌 접근,
 * 존재하지 않는 채널 프레임 접근, 컨텍스트 메모리 설정 전 채널 프레임 접근, 채널 활성화 중 잠긴 레지스터 접근, 예약 비트에 1
 * 쓰기, NSEC_STATUS의 비트 18과 19 쓰기(다른 쪽이 요청한 작업을 재개하거나 취소함), Device 속성의 단일 전송 외에 주소가
 * 증가하지 않는 경우 등이 위반이다. 물리 채널은 우선순위에 따른 중재만 모델링한다. 버스트 형태, 저전력 상태에서의 상태 손실,
 * 트리거의 4단계 핸드셰이크는 모델링하지 않는다. 트리거는 여기서 신호 레벨로 처리한다. 명령 링크, 소프트웨어 트리거, 트리거
 * 출력, GPO, 일시 정지, DISABLECMD, CLEARCMD, 전체 채널 대상 요청, 명령 트리거, 주변 장치 흐름 제어, 양쪽 트리거, 유한 횟수
 * 재시작은 모델링하지 않으며 드라이버가 요청하면 위반이다. */
#ifndef DMA250_MODEL_H
#define DMA250_MODEL_H

#include "kw_sim_model.h"

#define DMA250_MODEL_CHANNELS   32u
#define DMA250_MODEL_FIFO       4u          /* entries at the most / 최대 항목 수 */
#define DMA250_MODEL_SIZE       0x4000u     /* bytes of the register block / 레지스터 블록의 바이트 수 */
#define DMA250_MODEL_CONTEXT    64u         /* bytes of context memory per channel / 채널당 컨텍스트 메모리 바이트 수 */
#define DMA250_MODEL_IIDR       0x2500043Bu

struct dma250_model_chan {
    /* registers; src, dst, nsrc and ndst (the halves of CH_XSIZE) advance
     * 레지스터다. src, dst와 CH_XSIZE의 두 절반인 nsrc, ndst는 전송하면서 갱신된다. */
    uint32_t status, intren, ctrl, src, dst, nsrc, ndst, srccfg, dstcfg, inc, srctrig, dsttrig, autocfg, linkaddr, errinfo, chcfg;
    uint32_t src0, dst0, n0;            /* what a restart begins with / 재시작할 때 쓰는 초깃값 */
    uint8_t  fifo[DMA250_MODEL_FIFO][8];
    uint32_t first, fill;               /* units read and not written / 읽었지만 아직 쓰지 않은 단위 수 */
    uint32_t block;                     /* units left of the request that is being served / 처리 중인 요청의 남은 단위 수 */
    uint32_t stop_ticks;                /* until a stop is confirmed; counts only while `stopping`
                                         * 정지 확인까지 남은 틱 수다. stopping인 동안만 센다. */
    uint8_t  valid;                     /* its context has been set up / 해당 컨텍스트가 설정됐다. */
    uint8_t  enabled, stopping, checked, ending;
};

struct dma250_model {
    const struct kw_sim_env *env;
    struct dma250_model_chan ch[DMA250_MODEL_CHANNELS];
    uint32_t irq_comb, irq_chan, nchan, bus_log2, ntrig, tz, req_first, tied, fifo;
    uint32_t iidr;                      /* DMA250_MODEL_IIDR after the init / 초기화 후에는 DMA250_MODEL_IIDR이다. */
    uint32_t ctrl, status, cntxbase, chptr, statusptr;
    uint32_t context_writes;            /* writes of CNTXBASE / CNTXBASE 쓰기 횟수 */
    uint32_t budget;                    /* units it may still write; ~0: no limit
                                         * 더 쓸 수 있는 단위 수다. ~0이면 제한이 없다. */
    uint64_t progress;
    uint32_t stop_delay;                /* ticks; ~0: never / 틱 수다. ~0이면 영원히 확인하지 않는다. */
    uint8_t  init_pending, context_dead, eager, done_early, single_only, cfgerr;
    uint32_t context_hit;               /* bit n: the next context access of channel n fails
                                         * 비트 n이 설정되면 채널 n의 다음 컨텍스트 접근이 실패한다. */
};

/* Power-on state. cfg->irq: [0] the combined line, [1] the line of channel 0, that of channel n is irq[1] + n; 0: not wired.
 * cfg->param: [0] channels, 1 to 32; [1] log2 of the bytes of the data bus; [2] channels whose trigger inputs are wired, the
 * first ones, at most 16; 0: a build without triggers; [3] 1: a build with TrustZone; [4] first request line; [5] 1: the
 * context memory is tied off, else CNTXBASE sets it up; [6] entries of the FIFO; [7] 1: channel 0 runs at reset.
 * Channel n uses four request lines from param[4] + 4 n: source block, source unit, destination block, destination unit.
 * 전원을 켠 초기 상태다. cfg->irq[0]은 통합 라인이고 [1]은 채널 0의 라인이다. 채널 n의 라인은 irq[1] + n이며 0은 미연결이다.
 * cfg->param[0]은 채널 수(1~32), [1]은 데이터 버스의 바이트 수에 log2를 취한 값이다. [2]는 앞에서부터 트리거 입력이 연결된
 * 채널 수로 최대 16이고 0은 트리거가 없는 구성이다. [3]이 1이면 TrustZone이 있다. [4]는 첫 요청 라인이다. [5]가 1이면 컨텍스트
 * 메모리를 연결하지 않고 그 외에는 CNTXBASE로 설정한다. [6]은 FIFO 항목 수다. [7]이 1이면 리셋할 때 채널 0이 실행된다. 채널
 * n은 param[4] + 4 n부터 요청 라인 네 개를 소스 블록, 소스 단위, 목적지 블록, 목적지 단위 순서로 쓴다. */
void dma250_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_ops dma250_model_ops;
extern const struct kw_sim_model_desc dma250_model_desc;

/* ---- knobs. After the init: no limit, a stop takes one tick, everything else 0 ----
 * 테스트 제어. 초기화 직후에는 제한이 없고 정지는 한 틱 걸리며 나머지는 모두 0이다. */

/* From now on the model writes at most `units` units, all channels together; ~0: no limit. It reads ahead of that as far as
 * the FIFO goes.
 * 지금부터 모든 채널을 합쳐 최대 units단위만 쓴다. ~0이면 제한이 없다. 읽기는 그보다 앞서 FIFO에 들어가는 만큼 진행한다. */
void dma250_model_budget(struct dma250_model *m, uint32_t units);
/* Ticks until a stop is confirmed, those that wait included; ~0: never. From the request on the channel moves nothing.
 * 대기하는 틱을 포함해 정지가 확인될 때까지의 틱 수다. ~0이면 끝내 확인하지 않는다. 요청한 시점부터 채널은 데이터를 옮기지
 * 않는다. */
void dma250_model_stop_delay(struct dma250_model *m, uint32_t ticks);
/* 1: a copy between memories runs to its end inside the write that enables it.
 * 1이면 메모리 간 복사를 활성화하는 쓰기 안에서 복사가 끝난다. */
void dma250_model_eager(struct dma250_model *m, int on);
/* 1: STAT_DONE is there one tick before ENABLECMD falls.
 * 1이면 ENABLECMD가 내려가기 한 틱 전에 STAT_DONE이 설정된다. */
void dma250_model_done_early(struct dma250_model *m, int on);
/* 1: the peripherals ask for single units only: a level that means a block is presented as a single request.
 * 1이면 주변 장치가 단일 단위만 요청한다. 블록을 뜻하는 신호 레벨도 단일 요청으로 전달한다. */
void dma250_model_single_only(struct dma250_model *m, int on);
/* The next command fails its configuration check.
 * 다음 명령은 설정 검사에 실패한다. */
void dma250_model_cfgerr(struct dma250_model *m);
/* The next access to the context memory of channel n, which must be enabled, fails. The channel raises STAT_ERR and the unit
 * STAT_CTXERR; while that is set every enabled channel is stopped and raises STAT_STOPPED alone.
 * 활성화된 채널 n의 다음 컨텍스트 메모리 접근이 실패한다. 채널은 STAT_ERR를, 장치는 STAT_CTXERR를 설정한다. STAT_CTXERR가
 * 설정된 동안 활성화된 모든 채널은 멈추고 STAT_STOPPED만 설정한다. */
void dma250_model_ctxerr(struct dma250_model *m, uint32_t n);
/* Fills every register of a disabled channel with values that are wrong for any transfer: a driver that trusts one shows.
 * 비활성 채널의 모든 레지스터를 어떤 전송에도 맞지 않는 값으로 채운다. 이전 값을 믿고 쓰는 드라이버를 찾아낼 수 있다. */
void dma250_model_poison(struct dma250_model *m, uint32_t n);
/* A number that has changed when a tick did something.
 * 틱에서 작업을 수행하면 바뀌는 수 */
uint64_t dma250_model_progress(const struct dma250_model *m);

#endif /* DMA250_MODEL_H / DMA250_MODEL_H 헤더 가드 */
