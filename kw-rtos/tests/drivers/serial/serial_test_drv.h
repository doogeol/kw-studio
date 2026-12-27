/* Drivers of the serial tests: a clock controller, a UART without interrupt operations, a handler of the test.
 * 직렬 통신 테스트용 드라이버다. 클록 컨트롤러와 인터럽트 연산이 없는 UART, 테스트용 핸들러가 있다. */
#ifndef SERIAL_TEST_DRV_H
#define SERIAL_TEST_DRV_H

#include <kw/drivers/serial.h>

/* Clock "uclk": bit n of uclk_on is 1 while clock n has users (the gate of the UART models); its rate.
 * uclk 클록의 상태와 주파수다. 클록 n에 사용자가 있는 동안 uclk_on의 비트 n이 1이다(UART 모델의 게이트). */
#define UCLK_CLOCKS 4u
extern uint32_t uclk_on;
extern uint32_t uclk_hz[UCLK_CLOCKS];

/* UART "puart": only the three mandatory operations. What the class core asked of it:
 * puart UART는 필수 연산 세 개만 제공한다. 클래스 코어에서 요청한 내용을 기록한다. */
struct puart_data {
    struct kw_serial_port port;
};
extern uint32_t puart_fills, puart_reads;

/* Device "uhook": its handler calls this function, if there is one.
 * uhook 장치의 핸들러는 이 함수가 있으면 호출한다. */
extern void (*uhook_fn)(void);

#endif
