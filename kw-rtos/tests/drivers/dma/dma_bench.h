/* The bench of the DMA tests: the simulated world around one controller, always the device with the label dma0.
 *
 * dma_suite.c holds the cases that every controller must pass. It knows the controller through this header only. Three
 * files belong to it:
 *     dma_bench.c           the part of the bench that is the same for every controller
 *     bench_<ip>.c          the controller model, its reset and its knobs ("each bench" below)
 *     test_<ip>.c           dma_bench_extra(): the cases of that controller alone
 * A test with a main() of its own, for example on the real kernel, uses the first two. dma.inc has the lists for
 * kw_add_host_test(), dmatest.overlay.dts the devices that every area shares; the overlay of a controller adds dma0 and the
 * property dmas of dmatest0. bench_simdma.c and simdma.overlay.dts are the example.
 *
 * One host thread uses the bench at a time, and none of it while a model runs. Hooks of the bus (kw_sim_at_access()) may call
 * it.
 * DMA 테스트 환경은 항상 dma0 레이블이 붙은 컨트롤러 하나의 주변을 시뮬레이션한다. dma_suite.c에는 모든 컨트롤러가 통과해야
 * 하는 테스트가 있으며 컨트롤러는 이 헤더를 통해서만 안다. 세 파일이 한 묶음이다. dma_bench.c에는 모든 컨트롤러가 공유하는
 * 부분이, bench_<ip>.c에는 컨트롤러 모델과 리셋, 조절값(아래의 개별 테스트 환경)이 있다. test_<ip>.c의 dma_bench_extra()에는
 * 해당 컨트롤러 전용 테스트가 있다. 실제 커널에서처럼 자체 main()이 있는 테스트는 앞의 두 파일을 쓴다. dma.inc에는
 * kw_add_host_test()용 목록이 있고 dmatest.overlay.dts에는 모든 영역이 공유할 장치가 있다. 컨트롤러 오버레이는 dma0과
 * dmatest0의 dmas 속성을 추가한다. 예시는 bench_simdma.c와 simdma.overlay.dts다. 호스트 스레드는 한 번에 하나만 이 환경을
 * 사용하며 모델 실행 중에는 사용하지 않는다. 버스 훅(kw_sim_at_access())에서는 호출할 수 있다. */
#ifndef DMA_BENCH_H
#define DMA_BENCH_H

#include <stdint.h>
#include "dmadev_model.h"
#include "kw_sim_bus.h"

/* What the hardware build that dma_bench_reset() set up last can do, and what its driver must report.
 * dma_bench_reset()이 마지막으로 설정한 하드웨어 구성의 기능과 드라이버가 보고해야 하는 내용 */
struct dma_bench_caps {
    uint32_t nchan;             /* channels the driver offers: of the model, at most KW_CFG_DMA_CHANNELS
                                 * 드라이버가 제공하는 모델의 채널 수. 최대 KW_CFG_DMA_CHANNELS */
    uint32_t max_units;         /* longest transfer in units at burst 1 in this configuration, 0 = no limit
                                 * 이 구성에서 버스트가 1일 때의 최대 전송 단위 수. 0이면 제한 없음 */
    uint32_t ring_units;        /* longest ring in units, 0 = no limit / 링의 최대 단위 수. 0이면 제한 없음 */
    uint16_t burst_bytes;       /* bytes per burst, 0xFFFF = no limit / 버스트당 바이트 수. 0xFFFF이면 제한 없음 */
    uint8_t  bursts;            /* bit of value b set = a peripheral burst of b units exists
                                 * 값이 b인 비트가 켜져 있으면 주변 장치의 b단위 버스트를 지원한다. */
    uint8_t  max_width;         /* 4 or 8 / 4 또는 8 */
    uint8_t  mem_chan;          /* channel for copies, and / 복사에 쓸 채널과 */
    uint8_t  dev_chan, dev_req; /* the channel and the request of dmadev0: as the node dmatest0 names them
                                 * dmatest0 노드가 지정한 dmadev0의 채널과 요청 */
    uint8_t  dev_tx_req;        /* the request for the other direction, memory to dmadev0, on the same channel
                                 * 같은 채널에서 반대 방향인 메모리에서 dmadev0으로 보낼 때의 요청 */
    uint8_t  lost_on_stop;      /* units that may be lost when a device-to-memory transfer is stopped
                                 * 장치에서 메모리로 전송하다 멈출 때 잃을 수 있는 단위 수 */
    uint8_t  over_on_stop;      /* units a stopped transfer with a device may have written beyond len - left,
                                 * 주변 장치 전송을 정지했을 때 len - left보다 더 기록했을 수 있는 단위 수와 */
    uint8_t  over_on_copy;      /* and a stopped copy / 복사를 정지했을 때의 해당 단위 수 */
    uint8_t  ring_by_irq;       /* 1: the interrupt handler starts every round of a ring
                                 * 1이면 인터럽트 핸들러가 링을 한 바퀴씩 시작한다. */
    uint8_t  extra_us;          /* how much longer than KW_CFG_DMA_TIMEOUT_US a start or a stop may take
                                 * 시작 또는 정지 시간이 KW_CFG_DMA_TIMEOUT_US를 초과할 수 있는 양 */
};
extern struct dma_bench_caps dma_bench_caps;

/* ---- each bench: bench_<ip>.c ----
 * 개별 테스트 환경은 bench_<ip>.c에 있다. */

/* Power-on state of the whole world, then the probe of all devices: dma_bench_begin(), the controller model and
 * dma_bench_map(), the other models of this bench, dma_bench_caps, dma_bench_probe().
 * variant: 0 the normal build; 1 a derived build: other bursts if the controller can have them, and if it can be built so,
 * fewer channels than mem_chan needs, but dev_chan exists; above 1: free for test_<ip>.c.
 * 전체 환경을 전원 투입 상태로 만든 뒤 모든 장치를 probe한다. dma_bench_begin(), 컨트롤러 모델과 dma_bench_map(), 해당 환경의
 * 다른 모델, dma_bench_caps, dma_bench_probe() 순서다. variant가 0이면 일반 빌드다. 1은 파생 빌드로 가능하면 다른 버스트
 * 크기를 쓰고 dev_chan은 있지만 mem_chan에 필요한 수보다 적은 채널로 구성한다. 1보다 큰 값은 test_<ip>.c에서 자유롭게 쓴다. */
void dma_bench_reset(uint32_t variant);
/* The controller moves at most `units` more units, which happens before this returns if it can move them, and then waits: for
 * the next call, or for dma_bench_run(). 0: it waits from now on.
 * 컨트롤러는 최대 `units`단위를 더 옮기고 다음 호출 또는 dma_bench_run()까지 기다린다. 옮길 수 있다면 이 함수가 반환하기 전에
 * 옮긴다. 0이면 지금부터 기다린다. */
void dma_bench_step(uint32_t units);
/* No limit any more, and virtual time goes on until the controller has nothing to do that it can do. Not for a ring that no
 * peripheral paces: it has always something to do.
 * 제한을 없애고 컨트롤러가 더 할 수 있는 일이 없어질 때까지 가상 시간을 진행한다. 주변 장치로 속도를 조절하지 않는 링은 항상
 * 할 일이 있으므로 여기에 쓰지 않는다. */
void dma_bench_run(void);
/* 1: the hardware never confirms a stop. 0: it does, also one that has been asked for before.
 * 1이면 하드웨어가 정지를 절대 확인해 주지 않는다. 0이면 앞서 요청한 정지까지 확인한다. */
void dma_bench_stuck(int on);

/* ---- test_<ip>.c ----
 * test_<ip>.c 파일 */

/* The cases of this controller. main() of dma_suite.c calls it behind the common ones.
 * 이 컨트롤러 전용 테스트다. dma_suite.c의 main()이 공통 테스트 뒤에 호출한다. */
void dma_bench_extra(void);

/* ---- dma_bench.c, for the benches ----
 * 테스트 환경용 dma_bench.c */

/* The bus is reset, no device has been probed, the data of dma0 (data_size bytes) and of dmatest0 are zero, the peripheral
 * dma_bench_dev is at its address: units of 4 bytes, 16 units deep, threshold 1, on the request lines rx and rx + 1, tx and
 * tx + 1.
 * 버스를 리셋했고 아직 어떤 장치도 probe하지 않았다. dma0의 데이터(data_size바이트)와 dmatest0의 데이터는 0이다. 주변 장치
 * dma_bench_dev는 지정된 주소에 있다. 단위는 4바이트, 깊이는 16단위, 임계값은 1이며 요청선은 rx와 rx + 1, tx와 tx + 1이다. */
void dma_bench_begin(uint32_t data_size, uint32_t rx, uint32_t tx);
/* Puts the model of the controller at `base`. Its accesses go through dma_bench_fault(), and it must have been initialised
 * with dma_bench_env.
 * `base`에 컨트롤러 모델을 배치한다. 접근은 dma_bench_fault()를 거친다. 모델은 dma_bench_env로 초기화했어야 한다. */
void dma_bench_map(uintptr_t base, uint32_t size, const struct kw_sim_model_ops *ops, void *model);
/* Probes all devices, the early ones first.
 * 초기 장치부터 시작해 모든 장치를 probe한다. */
void dma_bench_probe(void);
/* The environment for the model of the controller: that of the bus, but dma_bench_fail() can refuse an access of the model,
 * which then gets -1 without a violation, a bus error; and it counts for the two functions below.
 * 컨트롤러 모델의 환경은 버스와 같다. 단 dma_bench_fail()이 모델의 접근을 거부할 수 있다. 이때 모델은 위반 기록 없이 버스
 * 오류인 -1을 받는다. 아래 두 함수용 집계도 한다. */
extern const struct kw_sim_env dma_bench_env;

/* ---- dma_bench.c, for the tests ----
 * 테스트용 dma_bench.c */

/* The peripheral at the other end of dev_chan.
 * dev_chan 반대편의 주변 장치 */
extern struct dmadev_model dma_bench_dev;
/* 1: the interrupt lines of the controller are masked, as if its handler were held back. 0: they are on, and what is pending
 * is delivered. The state after a reset is 0.
 * 1이면 핸들러 실행을 미룬 것처럼 컨트롤러의 인터럽트 선을 마스킹한다. 0이면 선을 켜고 대기 중인 인터럽트를 전달한다. 리셋
 * 직후는 0이다. */
void dma_bench_hold(int on);
/* 1 if the controller drives one of its interrupt lines, masked or not.
 * 마스킹 여부와 상관없이 컨트롤러가 인터럽트 선 하나라도 구동하면 1이다. */
int  dma_bench_line(void);
/* Data accesses of the controller to [bus, bus + len) end with a bus error; len 0: none.
 * 컨트롤러가 [bus, bus + len)에 데이터 접근을 하면 버스 오류로 끝난다. len이 0이면 해당 영역이 없다. */
void dma_bench_fail(uint32_t bus, uint32_t len);
/* Bytes that the controller has written to memory or to the peripheral since dma_bench_mark().
 * dma_bench_mark() 이후 컨트롤러가 메모리나 주변 장치에 쓴 바이트 수 */
uint32_t dma_bench_written(void);
void dma_bench_mark(void);
/* No access of the controller may meet [base, base + size), whoever has started the transfer: a judge that knows nothing of the
 * checks of class and driver. Each access is a violation and moves nothing. For one reset; at most 8 blocks.
 * 누가 전송을 시작했든 컨트롤러는 [base, base + size)에 접근하면 안 된다. 클래스와 드라이버의 검사와 독립적으로 판정한다.
 * 접근마다 위반으로 기록하며 아무것도 옮기지 않는다. 리셋 한 번에 최대 8블록까지 정한다. */
void dma_bench_closed(uint32_t base, uint32_t size);
/* Such accesses since the reset.
 * 리셋 뒤 발생한 해당 접근 횟수 */
uint32_t dma_bench_trespasses(void);
/* Accesses of the controller that the bus has refused since the reset: outside every live mapping. Each is a violation, too.
 * 리셋 뒤 유효한 모든 매핑을 벗어나 버스가 거부한 컨트롤러 접근 횟수. 각각 위반이기도 하다. */
uint32_t dma_bench_refused(void);

/* Faults of the register interface of the controller, from its n-th register access from now on (n >= 1). They and the count
 * survive dma_bench_reset(), so a fault can hit the probe.
 * 지금부터 n번째 레지스터 접근(n >= 1)에 시작하는 컨트롤러 레지스터 인터페이스 장애다. 장애와 횟수는 dma_bench_reset()을
 * 거쳐도 유지해 probe 중에도 장애를 일으킬 수 있다. */
enum dma_bench_fault {
    DMA_FAULT_NONE,
    DMA_FAULT_ZEROS,                /* reads give 0; writes arrive / 읽으면 0이고 쓰기는 반영된다. */
    DMA_FAULT_ONES,                 /* reads give all ones; writes arrive / 읽으면 모든 비트가 1이고 쓰기는 반영된다. */
    DMA_FAULT_DEAF,                 /* reads work, writes are lost / 읽기는 동작하고 쓰기는 사라진다. */
    DMA_FAULT_OTHER                 /* reads give an unrelated number: another IP stands at this address
                                     * 관련 없는 값이 읽힌다. 이 주소에 다른 IP가 있다. */
};
void dma_bench_fault(enum dma_bench_fault what, uint32_t n);
/* Register accesses of the CPU to the controller since the last dma_bench_fault(): all of them, writes only.
 * 마지막 dma_bench_fault() 이후 CPU의 컨트롤러 레지스터 접근 횟수. 전체와 쓰기만 각각 센다. */
uint32_t dma_bench_accesses(void);
uint32_t dma_bench_writes(void);

#endif /* DMA_BENCH_H / DMA_BENCH_H 헤더 가드 */
