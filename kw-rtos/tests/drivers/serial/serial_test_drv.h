/* Drivers of the serial tests: a clock controller, a UART without interrupt operations, a handler of the test. */
#ifndef SERIAL_TEST_DRV_H
#define SERIAL_TEST_DRV_H

#include <kw/drivers/serial.h>

/* Clock "uclk": bit n of uclk_on is 1 while clock n has users (the gate of the UART models); its rate. */
#define UCLK_CLOCKS 4u
extern uint32_t uclk_on;
extern uint32_t uclk_hz[UCLK_CLOCKS];

/* UART "puart": only the three mandatory operations. What the class core asked of it: */
struct puart_data {
    struct kw_serial_port port;
};
extern uint32_t puart_fills, puart_reads;

/* Device "uhook": its handler calls this function, if there is one. */
extern void (*uhook_fn)(void);

#endif
