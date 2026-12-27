/* The driver xi2c with a place in front of its spinlock where a test can hold the handler.
 * 스핀락 직전에 테스트가 핸들러를 멈춰 둘 수 있는 xi2c 드라이버다. */
#include "late_entry.h"
#include "../../../drivers/i2c/xi2c.c"
