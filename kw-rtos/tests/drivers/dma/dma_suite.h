/* What dma_suite.c lends to test_<ip>.c: checks, buffers, the usual steps of a case. One host thread, virtual time.
 * dma_suite.c가 test_<ip>.c에 제공하는 검사, 버퍼, 일반적인 테스트 단계다. 호스트 스레드 하나와 가상 시간을 쓴다. */
#ifndef DMA_SUITE_H
#define DMA_SUITE_H

#include <stdint.h>
#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include "devicetree_generated.h"
#include "dma_bench.h"
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"

#define DMA (&kw_dev_dma0)

/* Counts a failed check and prints it with the case that runs.
 * 실패한 검사를 세고 실행 중인 테스트와 함께 출력한다. */
void suite_check(int ok, const char *file, int line, const char *what);
#define CHECK(c) suite_check(!!(c), __FILE__, __LINE__, #c)

/* A case: fresh(), any number of transfers, finish().
 * 테스트 한 건은 fresh(), 횟수 제한 없는 전송, finish() 순서다. */

/* A new world, dma_bench_reset(variant), in which the caller is a thread and interrupts are taken. The controller works.
 * claims: channels that the consumer dmatest0 claims in its probe (DMATEST_*); a test uses only the others itself.
 * dma_bench_reset(variant)로 새 환경을 만든다. 호출자는 스레드이며 인터럽트를 받는다. 컨트롤러는 정상이다. claims는 사용자
 * dmatest0가 probe에서 확보하는 채널(DMATEST_*)이다. 테스트에서는 나머지 채널만 직접 쓴다. */
void fresh(uint32_t variant, uint32_t claims);
/* Gives back what claim() and the consumer took, removes the driver, and checks that nobody broke a rule: no violation, no
 * mapping left.
 * claim()과 사용자가 확보한 것을 반납하고 드라이버를 제거한 뒤 위반도 남은 매핑도 없는지 확인한다. */
void finish(void);
void test_failed_resume_remove(void);

/* The channel is this test's from now on, with done() below as its callback; its reports go to `cb`.
 * 지금부터 테스트가 채널을 소유한다. 콜백은 아래의 done()이며 보고는 `cb`에 기록한다. */
void claim(uint32_t chan, uint32_t req);
struct suite_cb {
    uint32_t calls, in_handler;     /* reports since claim() or cb_clear(); how many of them came in an interrupt handler
                                     * claim() 또는 cb_clear() 이후의 보고 수와 그중 인터럽트 핸들러에서 온 수 */
    int      status;                /* the last one / 마지막 항목 */
};
extern struct suite_cb cb;
void cb_clear(void);

/* Two buffers, aligned for DMA. src has a pattern without a period of a power of two; dst is EMPTY where nothing arrived.
 * DMA에 맞춰 정렬한 버퍼 두 개. src는 주기가 2의 거듭제곱이 아닌 패턴이며 dst에서 아무것도 도착하지 않은 부분은 EMPTY다. */
#define SUITE_BYTES (70000u * 8u)
#define EMPTY       0xEEu
extern uint8_t src[], dst[];
/* Maps the first len bytes of src for reading, of dst for writing, after setting the two as above. The bus addresses.
 * 위처럼 설정한 뒤 src의 처음 len바이트를 읽기용, dst의 처음 len바이트를 쓰기용으로 매핑한다. 버스 주소를 얻는다. */
struct suite_bus { uint32_t src, dst, len; };
struct suite_bus map_both(uint32_t len);
void unmap_both(const struct suite_bus *b);
/* 1: the first `len` bytes of dst are those of src, and the rest of the buffer up to `size` is untouched. After unmap_both().
 * unmap_both() 후 dst의 처음 `len`바이트가 src와 같고 나머지가 `size`까지 그대로면 1이다. */
int  arrived(uint32_t len, uint32_t size);

/* The start of a transfer of the whole mapping on a channel that is claimed: between the two buffers, or on the side of the
 * peripheral with its data register. The peripheral gets the shape: `width`, DMADEV_DEPTH_MAX units deep, threshold `burst`;
 * a receive finds as many units of src in its FIFO as fit. The requests are on. The result of kw_dma_start().
 * 확보한 채널에서 매핑 전체를 전송하기 시작한다. 두 버퍼 사이 또는 주변 장치의 데이터 레지스터를 한쪽으로 쓴다. 주변 장치는
 * 단위 폭 `width`, 깊이 DMADEV_DEPTH_MAX단위, 임계값 `burst`로 설정한다. 수신 시 FIFO에 src의 단위를 들어가는 만큼 채운다.
 * 요청을 켠다. kw_dma_start()의 결과를 반환한다. */
int  launch(uint32_t chan, uint32_t dir, const struct suite_bus *b, uint32_t width, uint32_t burst, uint32_t flags);

#endif /* DMA_SUITE_H / DMA_SUITE_H 헤더 가드 */
