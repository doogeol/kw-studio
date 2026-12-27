/* Host simulation: register bus, interrupt controller, virtual time and the memory that devices see. A test places
 * models (kw_sim_model.h) at the register addresses of its devicetree, runs the driver and ends with
 * CHECK(kw_sim_violations == 0 && kw_sim_dma_live() == 0).
 *
 * The bus also defines the functions of kw/drv_arch.h (but not kw_soc_irq()) and of kw/dma_map.h: it is the interrupt
 * controller, the delay timer and the device-visible memory of the simulated chip. It runs no handler itself: whoever
 * simulates the CPU (kernel port or tests/harness/kw_stub_kernel.c) takes interrupts with kw_sim_irq_next().
 *
 * Unless a comment says otherwise a function may be called from any host thread and from the hooks, but not from a model
 * callback: a model talks to the bus through its struct kw_sim_env.
 * 호스트에서 레지스터 버스, 인터럽트 컨트롤러, 가상 시간, 장치가 보는 메모리를 시뮬레이션한다. 테스트는 devicetree의 레지스터
 * 주소에 모델(kw_sim_model.h)을 배치하고 드라이버를 실행한 뒤 CHECK(kw_sim_violations == 0 && kw_sim_dma_live() == 0)로
 * 끝낸다. 버스는 kw/drv_arch.h의 함수(kw_soc_irq() 제외)와 kw/dma_map.h의 함수도 정의한다. 모의 칩의 인터럽트 컨트롤러, 지연
 * 타이머, 장치가 접근하는 메모리 역할을 한다. 직접 핸들러를 실행하지 않으며 CPU를 시뮬레이션하는 쪽(커널 포트 또는
 * tests/harness/kw_stub_kernel.c)이 kw_sim_irq_next()로 인터럽트를 받는다. 별도 설명이 없으면 어떤 호스트 스레드와 훅에서도
 * 호출할 수 있지만 모델 콜백에서는 호출할 수 없다. 모델은 struct kw_sim_env를 통해 버스와 통신한다. */
#ifndef KW_SIM_BUS_H
#define KW_SIM_BUS_H

#include <stdint.h>
#include "kw_sim_model.h"

/* One address range. The object belongs to the test and must stay alive.
 * 주소 범위 하나다. 테스트가 소유하는 객체로 계속 유효해야 한다. */
struct kw_sim_region {
    uintptr_t base;                 /* bus address, e.g. KW_DT_UART0_REG_BASE / KW_DT_UART0_REG_BASE 같은 버스 주소 */
    uint32_t size;                  /* bytes; not 0 / 0이 아닌 바이트 수 */
    const struct kw_sim_model_ops *ops;     /* read and write are needed, tick may be NULL
                                             * read와 write는 필수이며 tick은 NULL이어도 된다. */
    void *model;                    /* first argument of the operations / 연산 함수의 첫 인자 */
    const char *name;               /* for messages / 메시지용 */
};

/* Power-on state of everything: no region, no mapping, time 0, all lines low and disabled, hooks and counters cleared.
 * Call it at the start of every test, while no other host thread uses the bus.
 * 모든 상태를 전원을 켠 직후로 만든다. 영역과 매핑이 없고 시간은 0이며 모든 라인은 낮은 레벨로 비활성화된다. 훅과 카운터도
 * 지운다. 매 테스트 시작 시 다른 호스트 스레드가 버스를 사용하지 않을 때 호출한다. */
void kw_sim_bus_reset(void);
/* Places a model on the bus. KW_OK; KW_EEXIST: overlaps a region or the window of DMA addresses (0x80000000 to
 * 0x8FFFFFFF); KW_ENOMEM: more than 32 regions; KW_EINVAL: r, its operations or its size are missing.
 * 버스에 모델을 배치한다. 성공하면 KW_OK다. 기존 영역이나 DMA 주소 범위(0x80000000~0x8FFFFFFF)와 겹치면 KW_EEXIST, 영역이
 * 32개를 넘으면 KW_ENOMEM, r이나 연산 함수 또는 크기가 빠지면 KW_EINVAL이다. */
int  kw_sim_bus_map(const struct kw_sim_region *r);
/* The environment to give to the init function of a model that this bus hosts.
 * 이 버스가 관리하는 모델의 초기화 함수에 넘길 환경이다. */
extern const struct kw_sim_env kw_sim_host_env;

/* Runs fn(arg) as the bus runs the callback of a model: no other access or step of time is under way. Then, as after a
 * register access, "interrupts may be pending now". For the far end of a model, bytes that arrive on a wire for example,
 * while other threads use the bus. fn calls functions of models only, not the bus.
 * 버스가 모델 콜백을 실행하듯 fn(arg)를 실행한다. 그동안 다른 접근이나 시간 진행은 없다. 이후에는 레지스터 접근 뒤처럼
 * 인터럽트가 대기 중일 수 있음을 알린다. 다른 스레드가 버스를 쓸 때 선으로 들어오는 바이트처럼 모델 반대편의 동작을 처리한다.
 * fn은 모델 함수만 호출하고 버스 함수는 호출하지 않는다. */
void kw_sim_bus_call(void (*fn)(void *arg), void *arg);

/* ---- rule violations ----
 * 규칙 위반 */
/* Number of broken rules since the reset: an unmapped address, an access across the end of a region, a bad width or
 * alignment (such a read gives all ones); DMA mapping errors; a device that touches memory not mapped for it; an
 * interrupt storm; whatever a model reports. A test that provokes one sets it back.
 * 리셋 이후의 위반 횟수다. 매핑되지 않은 주소, 영역 끝을 넘는 접근, 잘못된 폭이나 정렬(이 경우 읽으면 모든 비트가 1), DMA 매핑
 * 오류, 장치에 매핑되지 않은 메모리 접근, 인터럽트 폭주, 모델이 보고한 모든 위반을 센다. 의도적으로 위반을 일으킨 테스트가
 * 다시 초기화한다. */
extern uint32_t kw_sim_violations;
/* Text of the last violation with its two numbers, the count of accesses and the time; "" if there was none. Valid until
 * the next violation.
 * 마지막 위반 설명과 두 숫자, 접근 횟수, 시간을 담은 텍스트다. 위반이 없으면 ""이다. 다음 위반까지 유효하다. */
const char *kw_sim_last_violation(void);
/* Counts a violation. what: constant text; a, b: two numbers for the message.
 * 위반 한 건을 센다. what은 상수 텍스트이고 a와 b는 메시지에 쓸 두 숫자다. */
void kw_sim_violation(const char *what, uintptr_t a, uint32_t b);

/* ---- virtual time ----
 * 가상 시간 */
/* Microseconds since the reset. Time stands still except in kw_sim_time_advance().
 * 리셋 후 지난 마이크로초다. kw_sim_time_advance()에서만 시간이 흐른다. */
uint64_t kw_sim_time_us(void);
/* Lets `us` microseconds pass in one step: tick() of every model in the order of kw_sim_bus_map(), then the interrupt
 * poll. kw_arch_busy_wait(us), and with it every delay of a driver and kw_busy_wait(), is this call: nothing sleeps.
 * 한 번에 `us`마이크로초를 진행한다. kw_sim_bus_map() 순서로 각 모델의 tick()을 호출한 뒤 인터럽트를 폴링한다.
 * kw_arch_busy_wait(us)와 이를 쓰는 모든 드라이버 지연 및 kw_busy_wait()가 이 호출로 동작하며 실제로 잠들지는 않는다. */
void kw_sim_time_advance(uint32_t us);

/* ---- interrupt controller model ----
 * 인터럽트 컨트롤러 모델 */
/* 64 lines, all disabled after a reset; kw_arch_irq_enable() and _disable() of kw/drv_arch.h switch them. A line is
 * pending while a model drives its level high, and after kw_sim_irq_raise() until it has been delivered once.
 * 라인이 64개이며 리셋 뒤에는 모두 꺼져 있다. kw/drv_arch.h의 kw_arch_irq_enable()과 _disable()로 켜고 끈다. 모델이 라인
 * 레벨을 높게 유지하는 동안과 kw_sim_irq_raise() 후 한 번 전달될 때까지 해당 라인이 대기 상태다. */

/* Latches line (0 to 63; another one is a violation). Never runs a handler.
 * 라인을 래치한다. 0~63 외에는 위반이다. 핸들러를 실행하지 않는다. */
void kw_sim_irq_raise(uint32_t line);
/* The level that the model drives, 0 or 1; the latch does not count. 0 for a line that does not exist.
 * 모델이 설정한 레벨 0 또는 1이다. 래치는 고려하지 않는다. 없는 라인은 0이다. */
int  kw_sim_irq_level(uint32_t line);
/* Returns the lowest line that is enabled and pending and clears its latch, or -1. Whoever simulates the CPU calls it
 * wherever the interrupt core can take an interrupt, and runs kw_irq_dispatch(line) in interrupt context until it
 * returns -1; until the next call the handler of the returned line counts as running (kw_arch_irq_sync() waits for it).
 * An interrupt storm, a violation that disables the line: the line would be returned for the 1001st time without its
 * level having been low and without a new kw_sim_irq_raise() of it in between.
 * 활성화된 대기 라인 중 가장 낮은 번호를 반환하며 해당 래치를 지운다. 없으면 -1이다. CPU를 시뮬레이션하는 쪽은 인터럽트 코어가
 * 인터럽트를 받을 수 있는 지점마다 이 함수를 호출하고 -1이 나올 때까지 인터럽트 문맥에서 kw_irq_dispatch(line)을 실행한다.
 * 다음 호출 전까지는 반환한 라인의 핸들러가 실행 중인 것으로 본다(kw_arch_irq_sync()가 기다린다). 레벨이 한 번도 낮아지지 않고
 * 새 kw_sim_irq_raise()도 없었는데 같은 라인을 1001번째로 반환하려 하면 인터럽트 폭주로 판단한다. 이는 위반이며 해당 라인을
 * 끈다. */
int  kw_sim_irq_next(void);
/* Sets the function that the bus calls, without any lock, after every register access, step of time and enable of a line:
 * "interrupts may be pending now". NULL, as after a reset: none.
 * 레지스터 접근, 시간 진행, 라인 활성화 직후마다 버스가 잠금 없이 호출할 함수를 지정한다. 인터럽트가 대기 중일 수 있음을
 * 알리는 함수다. 리셋 직후처럼 NULL이면 없다. */
void kw_sim_bus_set_irq_poll(void (*poll)(void));

/* ---- bus masters: what a DMA controller model may do ----
 * 버스 마스터인 DMA 컨트롤러 모델이 할 수 있는 일 */
/* One access of a model to the bus. Only from its tick(), never from read() or write(): a transfer is noted there and
 * done later. env: ignored, any value. addr: inside a live DMA mapping of the right direction, or a register of ANOTHER
 * model; that model must not master the bus itself while it is reached this way. width: 1, 2 or 4 bytes. Does not count
 * as an access of the CPU. KW_OK, or KW_EINVAL after a violation; *value is then 0.
 * 모델이 버스에 한 번 접근한다. tick()에서만 호출한다. read()와 write()에서는 전송을 기록해 두기만 하고 나중에 수행한다. env는
 * 무시하므로 아무 값이나 가능하다. addr는 올바른 방향의 유효한 DMA 매핑 안이거나 다른 모델의 레지스터여야 한다. 이렇게
 * 접근받는 동안 상대 모델은 직접 버스 마스터가 될 수 없다. width는 1, 2, 4바이트다. CPU 접근으로 세지 않는다. 성공하면 KW_OK,
 * 위반하면 KW_EINVAL이며 이때 *value는 0이다. */
int  kw_sim_bus_master_read(void *env, uint32_t addr, uint32_t width, uint32_t *value);
int  kw_sim_bus_master_write(void *env, uint32_t addr, uint32_t width, uint32_t value);
/* Request lines from a peripheral to a DMA controller: 64 levels, low after a reset. env: ignored. Called by models and
 * by a test while nothing else runs: they take no lock. A line that does not exist: a violation, and reads 0.
 * 주변 장치에서 DMA 컨트롤러로 가는 요청 라인이다. 레벨 64개는 리셋 뒤 모두 낮다. env는 무시한다. 잠금을 잡지 않으므로 다른
 * 동작이 없을 때 모델이나 테스트가 호출한다. 없는 라인은 위반이며 0으로 읽힌다. */
void kw_sim_req_set(void *env, uint32_t req, int level);
int  kw_sim_req_get(void *env, uint32_t req);

/* ---- observing and disturbing ----
 * 관찰과 동작 교란 */
/* Register accesses of the CPU since the reset, refused ones included.
 * 리셋 이후 거부된 접근까지 포함한 CPU 레지스터 접근 횟수다. */
uint64_t kw_sim_access_count(void);
/* Calls fn(arg) once, right after the n-th register access from now (n >= 1), without any lock: a fault at an exact
 * place. A second call replaces the first one.
 * 지금부터 n번째 레지스터 접근 직후(n >= 1) 잠금 없이 fn(arg)를 한 번 호출해 정확한 지점에 오류를 일으킨다. 다시 호출하면 이전
 * 설정을 대체한다. */
void kw_sim_at_access(uint64_t n, void (*fn)(void *arg), void *arg);
/* Calls fn after every register access of the CPU, without any lock. value: read or written; is_write: 0 or 1. NULL: off.
 * CPU가 레지스터에 접근할 때마다 직후에 잠금 없이 fn을 호출한다. value는 읽거나 쓴 값이고 is_write는 0 또는 1이다. NULL이면
 * 끈다. */
void kw_sim_watch(void (*fn)(void *arg, uintptr_t addr, uint32_t width, uint32_t value, int is_write), void *arg);
/* Prints the last 64 register accesses to stderr, oldest first. For a debugger or a failed test: takes no lock.
 * 최근 레지스터 접근 64건을 오래된 순서로 stderr에 출력한다. 디버거나 실패한 테스트용이며 잠금을 잡지 않는다. */
void kw_sim_trace_dump(void);
/* Number of kw_dma_map() calls whose kw_dma_unmap() has not come yet.
 * 아직 kw_dma_unmap()이 호출되지 않은 kw_dma_map() 호출 수다. */
uint32_t kw_sim_dma_live(void);

/* ---- which host memory a device may touch, for tests of the guards ----
 * 가드 테스트용으로 장치가 접근할 수 있는 호스트 메모리를 정한다. */
/* The host's own kw_dt_ram[] is of no use for host addresses. A row: one RAM that a bus master reaches.
 * 호스트 자체의 kw_dt_ram[]으로는 호스트 주소를 검사할 수 없다. 한 행은 버스 마스터가 접근할 수 있는 RAM 하나다. */
struct kw_sim_ram { uintptr_t base; uint32_t size; };
/* From now on kw_dma_map() and kw_dma_ram_ok() know these n RAMs and no other memory. The rows stay the caller's and stay as
 * they are. n = 0, as after a reset: all host memory.
 * 이제 kw_dma_map()과 kw_dma_ram_ok()는 이 n개 RAM만 인식한다. 행은 호출자가 소유하며 내용을 유지해야 한다. 리셋 직후처럼 n =
 * 0이면 호스트 메모리 전체다. */
void kw_sim_dma_ram(const struct kw_sim_ram *rows, uint32_t n);
/* Where the load image of the running firmware lies, first byte and behind the last one: no device writes there. NULL, NULL, as
 * after a reset: nowhere.
 * 실행 중인 펌웨어 로드 이미지의 첫 바이트 주소와 끝 바로 다음 주소다. 어떤 장치도 여기에 쓰지 않는다. 리셋 직후처럼 NULL,
 * NULL이면 해당 영역이 없다. */
void kw_sim_dma_code(const void *start, const void *end);
/* 1: kw_dma_ram_ok() says yes to any address, until the next reset: for a test that looks at the descriptors of invented addresses and
 * lets no transfer run.
 * 1이면 다음 리셋까지 kw_dma_ram_ok()가 모든 주소를 허용한다. 가상 주소의 디스크립터만 확인하고 전송을 실행하지 않는 테스트에
 * 쓴다. */
void kw_sim_dma_any(int on);

#endif /* KW_SIM_BUS_H / KW_SIM_BUS_H 헤더 가드 끝. */
