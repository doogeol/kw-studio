/**
 * @file
 * \~english @brief kw-rom: access to registers and RAM, and the number of turns that a wait makes.
 *
 *           In the host tests (KW_HOST_TEST) every access is a call of the harness, tests/harness/bus.c: registers go to models
 *           of the devices, RAM addresses to arrays.
 * \~korean  @brief kw-rom의 레지스터 및 RAM 접근과 대기 반복 횟수다.
 *           호스트 테스트(KW_HOST_TEST)에서는 모든 접근이 하네스(tests/harness/bus.c) 호출이다. 레지스터는 장치 모델에, RAM
 *           주소는 배열에 연결한다.
 */
#ifndef KW_REG_H
#define KW_REG_H
#include <stdint.h>
#include <devicetree_facts.h>

#ifdef KW_HOST_TEST
uint32_t host_rd(uint32_t addr, uint32_t size);
void     host_wr(uint32_t addr, uint32_t size, uint32_t val);
void    *host_ram(uint32_t addr);
#define rd32(a)    host_rd((a), 4)
#define rd16(a)    host_rd((a), 2)
#define rd8(a)     host_rd((a), 1)
#define wr32(a, v) host_wr((a), 4, (v))
#define wr16(a, v) host_wr((a), 2, (v))
#define wr8(a, v)  host_wr((a), 1, (v))
#define ram_ptr(a) host_ram(a)
#else
#define rd32(a)    (*(volatile uint32_t *)(a))
#define rd16(a)    (*(volatile uint16_t *)(a))
#define rd8(a)     (*(volatile uint8_t *)(a))
#define wr32(a, v) ((void)(*(volatile uint32_t *)(a) = (v)))
#define wr16(a, v) ((void)(*(volatile uint16_t *)(a) = (uint16_t)(v)))
#define wr8(a, v)  ((void)(*(volatile uint8_t *)(a) = (uint8_t)(v)))
#define ram_ptr(a) ((void *)(a))
#endif

/**
 * \~english @brief Bounds are counted polls.
 *           One millisecond = the polls the fastest poll loop can make at the reset clock, so a bound never ends before its
 *           nominal time; a slower clock or bus only lengthens it. The delay loop is counted in the same way with
 *           KW_DT_LOOP_CYCLES.
 * \~korean  @brief 폴링 횟수로 한도를 정한다.
 *           리셋 클록에서 가장 빠른 폴링 루프가 1 ms 동안 돌 수 있는 횟수를 1 ms로 잡아 지정한 시간보다 일찍 끝나지 않는다.
 *           클록이나 버스가 느리면 시간만 늘어난다. 지연 루프도 KW_DT_LOOP_CYCLES로 같은 방식으로 센다.
 */
#define KW_POLLS_PER_MS ((KW_DT_RESET_HZ / 1000u + KW_DT_POLL_CYCLES - 1u) / KW_DT_POLL_CYCLES)
#define KW_LOOPS_PER_MS ((KW_DT_RESET_HZ / 1000u + KW_DT_LOOP_CYCLES - 1u) / KW_DT_LOOP_CYCLES)
#define TMO(ms)  ((uint32_t)(ms) * KW_POLLS_PER_MS)
#endif
