/* Data of the example driver acme_uart.c.
 * 예제 드라이버 acme_uart.c의 데이터다. */
#ifndef ACME_UART_H
#define ACME_UART_H
#include <stdint.h>
struct acme_uart_data {
    uint32_t lost;
};
#endif
