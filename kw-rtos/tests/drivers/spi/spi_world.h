/* The controllers of spi.overlay.dts on the simulated bus. For the suites of class spi and of class flash. With
 * spi_dma.overlay.dts, spi_dma250.overlay.dts or spi_pl330.overlay.dts behind it also their DMA controller.
 * spi 및 flash 클래스 테스트용으로 모의 버스에 연결한 spi.overlay.dts의 컨트롤러다. 뒤에 spi_dma.overlay.dts,
 * spi_dma250.overlay.dts 또는 spi_pl330.overlay.dts가 있으면 DMA 컨트롤러도 포함한다. */
#ifndef SPI_WORLD_H
#define SPI_WORLD_H

#include "devicetree_generated.h"
#include "xqspi_model.h"
#include "xspi_model.h"
#if KW_DT_CLASS_DMA > 0
#include <kw/drivers/spi_dma.h>
#endif

#define SPI_WORLD_HZ 100000000u                 /* clock of the controllers / 컨트롤러의 클록 */
/* What the instance spi0 of the chip under test has. Another depth than 16 stands for a revision without CTRL.RXDIS.
 * 테스트 대상 칩의 spi0 인스턴스 사양이다. 깊이가 16이 아니면 CTRL.RXDIS가 없는 리비전이다. */
#ifndef SPI_WORLD_LINES
#define SPI_WORLD_LINES 4u
#endif
#ifndef SPI_WORLD_DEPTH
#define SPI_WORLD_DEPTH 16u
#endif
/* The DMA controller of the overlay: 80 (PL080), 250 (DMA-250) or 330 (DMA-330).
 * 오버레이의 DMA 컨트롤러는 80(PL080), 250(DMA-250), 330(DMA-330) 중 하나다. */
#ifndef SPI_WORLD_DMA
#define SPI_WORLD_DMA 80
#endif
/* Mappings that the driver of the DMA controller keeps for itself: the DMA-330 has the programs of its channels in RAM.
 * DMA 컨트롤러 드라이버 자체에서 유지하는 매핑이다. DMA-330은 채널 프로그램을 RAM에 둔다. */
#define SPI_WORLD_MAPPED (SPI_WORLD_DMA == 330 ? 1u : 0u)
/* Bit i: controller i is an xqspi, not an xspi. spi_q0, spi_q1 and spi_q3.overlay.dts say so in the devicetree.
 * 비트 i가 켜져 있으면 컨트롤러 i는 xspi가 아닌 xqspi다. devicetree의 spi_q0, spi_q1, spi_q3.overlay.dts에서 지정한다. */
#ifndef SPI_WORLD_Q
#define SPI_WORLD_Q 0u
#endif
#define SPI_WORLD_IS_Q(i) ((SPI_WORLD_Q >> (i) & 1u) != 0u)

extern struct xspi_model spi_hw[4];             /* spi0 to spi3; those of SPI_WORLD_Q are idle, their models are in spi_q[]
                                                 * spi0부터 spi3까지다. SPI_WORLD_Q에 해당하는 항목은 유휴 상태이고 해당 모델은
                                                 * spi_q[]에 있다. */
extern struct xqspi_model spi_q[4];
/* The model of spi0 and of spi3, whichever it is: what both have carries the same names.
 * 종류와 관계없이 spi0과 spi3의 모델을 가리킨다. 두 모델의 공통 항목은 이름이 같다. */
#if SPI_WORLD_Q & 1
#define spi_hw0 spi_q[0]
#else
#define spi_hw0 spi_hw[0]
#endif
#if SPI_WORLD_Q & 8
#define spi_hw3 spi_q[3]
#else
#define spi_hw3 spi_hw[3]
#endif
/* Maps the four models, in power-on state, with nothing behind the chip selects, and the DMA controller. Behind
 * kw_sim_bus_reset(), with no device in use. env: what the models of the SPI controllers see.
 * 전원을 켠 초기 상태로 네 모델과 DMA 컨트롤러를 매핑한다. 어느 칩 선택 라인에도 장치가 없다. kw_sim_bus_reset() 후 사용 중인
 * 장치가 없을 때 호출한다. env는 SPI 컨트롤러 모델이 보는 환경이다. */
void spi_world_map(const struct kw_sim_env *env);
/* Puts a device at a chip select of controller i. NULL: none.
 * 컨트롤러 i의 칩 선택 라인에 장치를 연결한다. NULL이면 장치가 없다. */
void spi_world_attach(uint32_t i, uint32_t cs, struct spi_slave *s);
/* From now on every selection of a line of controller i that has its bit in `lines` is a violation of the bus. 0: none is.
 * 지금부터 컨트롤러 i에서 lines에 비트가 설정된 라인을 선택할 때마다 버스 위반으로 본다. 0이면 해당 라인이 없다. */
void spi_world_close(uint32_t i, uint32_t lines);
/* Power of spi0 is gone, or nothing changes in it any more. Hooks for kw_sim_at_access(); arg is not used.
 * spi0의 전원이 끊기거나 더 이상 상태가 바뀌지 않는다. kw_sim_at_access()용 훅이며 arg는 쓰지 않는다. */
void spi_world_kill0(void *arg);
void spi_world_freeze0(void *arg);
/* The driver of controller i forgets everything: before its next first probe.
 * 다음 최초 probe 전에 컨트롤러 i의 드라이버 상태를 모두 지운다. */
void spi_world_forget(uint32_t i);

#if KW_DT_CLASS_DMA > 0
/* What the driver of controller i keeps about its DMA.
 * 컨트롤러 i의 드라이버가 보관하는 DMA 정보 */
struct kw_spi_dma *spi_world_dma(uint32_t i);
/* The driver of the DMA controller forgets who has claimed its channels: before its next first probe.
 * 다음 최초 probe 전에 DMA 컨트롤러 드라이버가 어느 채널을 누가 확보했는지 지운다. */
void spi_world_unclaim(void);
/* One access of the DMA controller ends with a bus error: the n-th one from now on (n >= 1) of this kind. 0: none.
 * 지금부터 DMA 컨트롤러가 이 유형으로 n번째 접근할 때(n >= 1) 한 번만 버스 오류가 난다. 0이면 오류가 없다. */
enum spi_world_access { SPI_DMA_RX_REG, SPI_DMA_RX_MEM, SPI_DMA_TX_MEM, SPI_DMA_TX_REG, SPI_DMA_ACCESSES };
void spi_world_fail(enum spi_world_access kind, uint32_t n);
/* Accesses of each kind since spi_world_map().
 * spi_world_map() 이후 유형별 접근 횟수 */
extern uint32_t spi_world_count[SPI_DMA_ACCESSES];
/* Channels that have been switched on since spi_world_map().
 * spi_world_map() 이후 켠 채널 */
extern uint32_t spi_world_starts;
/* From now on the DMA controller confirms no stop of a channel.
 * 지금부터 DMA 컨트롤러는 채널 정지를 확인해 주지 않는다. */
void spi_world_no_stop(void);
/* It does again, also a stop that has been asked for before.
 * 이전에 요청한 정지까지 다시 확인해 준다. */
void spi_world_stop_again(void);
/* From this time on (microseconds of the bus) the request lines of spi0 have no fault (stop_after, hold). ~0: never.
 * 버스 시간으로 이 시점(마이크로초)부터 spi0의 요청 라인에 결함(stop_after, hold)이 사라진다. ~0이면 사라지지 않는다. */
extern uint64_t spi_world_repair_at;
/* The largest burst that the drivers may use with a threshold of `depth` / 2.
 * 임계값이 depth / 2일 때 드라이버가 쓸 수 있는 최대 버스트 크기 */
uint32_t spi_world_burst(uint32_t depth);
#endif

#endif /* SPI_WORLD_H / SPI_WORLD_H 헤더 가드 */
