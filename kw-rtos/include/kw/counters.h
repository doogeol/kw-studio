/**
 * @file
 * \~english @brief kw-rtos counters: named event counters of drivers and applications, without registration (KW_CFG_COUNTERS).
 *
 *               KW_COUNTER(uart_overrun);                at file scope
 *               KW_COUNT(uart_overrun);                  in code
 *
 *           The words lie together in one section that the command status prints; a tool finds the name in the ELF file.
 * \~korean  @brief kw-rtos에서 등록 없이 이름을 붙여 쓰는 드라이버와 애플리케이션 이벤트 카운터다(KW_CFG_COUNTERS).
 *           파일 범위에서 KW_COUNTER(uart_overrun);을, 코드에서 KW_COUNT(uart_overrun);을 쓴다. 워드들은 한 섹션에 모이고 status
 *           명령이 출력한다. 도구는 ELF 파일에서 이름을 찾는다.
 */
#ifndef KW_COUNTERS_H
#define KW_COUNTERS_H

#include <stdint.h>
#include <kw/kw_config.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief KW_COUNTER(name): defines a counter of this file, 4 bytes of RAM, 0 at the start.
 *           At file scope. KW_COUNT(name): adds 1. Not atomic: a count may be lost between cores, or between a thread and a
 *           handler. Any context, fault handlers included. Without KW_CFG_COUNTERS neither leaves anything in the image.
 * \~korean  @brief KW_COUNTER(name)은 파일 범위에서 이 파일의 카운터를 정의한다.
 *           RAM 4바이트를 쓰며 초깃값은 0이다. KW_COUNT(name)은 1을 더한다. 원자 연산이 아니어서 코어 간 또는 스레드와 핸들러
 *           사이에서 횟수가 누락될 수 있다. fault 핸들러를 포함한 모든 문맥에서 쓴다. KW_CFG_COUNTERS가 없으면 둘 다 이미지에
 *           아무것도 남기지 않는다.
 */
#if KW_CFG_COUNTERS
#if KW_CFG_SIM_BUS                  /* the object format of a host may have no such section names: a plain word
                                     * 호스트 오브젝트 형식이 이런 섹션 이름을 지원하지 않을 수 있어 일반 워드를 쓴다. */
#define KW_COUNTER(name) static uint32_t name
#else
#define KW_COUNTER(name) static uint32_t name __attribute__((section(".bss.kw_cnt." #name), used))
#endif
#define KW_COUNT(name)   ((void)(name)++)
/**
 * \~english @brief All counters of the image, [start, end): symbols of the linker script.
 * \~korean  @brief 이미지의 모든 카운터를 담은 [start, end) 범위다.
 *           경계는 링커 스크립트 심볼이다.
 */
extern uint32_t __kw_cnt_start[], __kw_cnt_end[];
#else
#define KW_COUNTER(name) _Static_assert(1, #name)
#define KW_COUNT(name)   ((void)0)
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_COUNTERS_H / KW_COUNTERS_H 끝 */
