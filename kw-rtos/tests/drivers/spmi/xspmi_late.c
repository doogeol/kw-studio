/* The driver xspmi with a place in front of its spinlock where a test can hold the handler.
 * 스핀락 직전에 테스트가 핸들러를 멈춰 둘 수 있는 xspmi 드라이버다. */
#include "../i2c/late_entry.h"
#include "../../../drivers/spmi/xspmi.c"
