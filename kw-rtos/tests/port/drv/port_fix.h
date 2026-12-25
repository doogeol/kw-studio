/* What a board offers the driver items of port_drv, and time.clock of port_conf. boards/<board>/port_fixture.h, also that of a base of the board, defines the
 * names below; every one may be left out, and the items that need it are then skipped with code 4. A device is named by its label or
 * by an alias of the devicetree: &kw_dev_uart1, KW_DT_ALIAS_TEST_UART. Writing to storage needs a partition that holds nothing.
 *
 *   PORT_FIX_UART_LOOPBACK  a serial device, not the console, whose TX is wired to its RX
 *   PORT_FIX_I2C_BUS        an I2C bus, and on it
 *   PORT_FIX_I2C_ADDR       the address of a device that answers and that a read does not disturb,
 *   PORT_FIX_I2C_REG        one of its registers with an address of 8 bits
 *   PORT_FIX_I2C_VALUE      and the content of that register; left out: any content that stays the same
 *   PORT_FIX_SPMI_BUS       an SPMI bus, and on it
 *   PORT_FIX_SPMI_SID       the slave ID of the PMIC,
 *   PORT_FIX_SPMI_REG       a register address,
 *   PORT_FIX_SPMI_VALUE     and its content; left out: any
 *   PORT_FIX_NOR_JEDEC      JEDEC ID of the first flash, maker << 16 | type << 8 | capacity
 *   PORT_FIX_SCRATCH_INDEX  kw,index of a partition whose content the items may destroy. The item of the class that its device
 *                           belongs to uses it; with storage of several classes there is one for each:
 *   PORT_FIX_FLASH_INDEX, PORT_FIX_BLOCK_INDEX, PORT_FIX_MMC_INDEX
 *   PORT_FIX_WDT_MAY_RESET  1: the board may be reset by its watchdog; left out: wdt.reset is skipped with code 3
 *
 * An item that is skipped with code 4 keeps the board below level 4. A board that has a device of a class and can never offer what
 * its items need says so, and they are skipped with code 2, which counts:
 *   PORT_FIX_ABSENT_SERIAL, _I2C, _FLASH, _BLOCK, _MMC, _SPMI, _WATCHDOG   1, with the reason in a comment beside it
 *   PORT_FIX_ABSENT_CLOCK   1: a simulator, whose time nobody can measure; time.clock is skipped with code 2, not 3 */
#ifndef PORT_FIX_H
#define PORT_FIX_H
#include "devicetree_generated.h"

#ifdef PORT_FIXTURE_H                   /* path of the file, from the build */
#include PORT_FIXTURE_H
#endif

#ifndef PORT_FIX_ABSENT_SERIAL
#define PORT_FIX_ABSENT_SERIAL 0
#endif
#ifndef PORT_FIX_ABSENT_CLOCK
#define PORT_FIX_ABSENT_CLOCK 0
#endif
#ifndef PORT_FIX_ABSENT_I2C
#define PORT_FIX_ABSENT_I2C 0
#endif
#ifndef PORT_FIX_ABSENT_FLASH
#define PORT_FIX_ABSENT_FLASH 0
#endif
#ifndef PORT_FIX_ABSENT_BLOCK
#define PORT_FIX_ABSENT_BLOCK 0
#endif
#ifndef PORT_FIX_ABSENT_MMC
#define PORT_FIX_ABSENT_MMC 0
#endif
#ifndef PORT_FIX_ABSENT_SPMI
#define PORT_FIX_ABSENT_SPMI 0
#endif
#ifndef PORT_FIX_ABSENT_WATCHDOG
#define PORT_FIX_ABSENT_WATCHDOG 0
#endif

#if defined(PORT_FIX_SCRATCH_INDEX) || defined(PORT_FIX_FLASH_INDEX) || defined(PORT_FIX_BLOCK_INDEX) || defined(PORT_FIX_MMC_INDEX)
#ifndef PORT_FIX_SCRATCH_INDEX
#define PORT_FIX_SCRATCH_INDEX 0u       /* no partition has it */
#endif
#ifndef PORT_FIX_FLASH_INDEX
#define PORT_FIX_FLASH_INDEX PORT_FIX_SCRATCH_INDEX
#endif
#ifndef PORT_FIX_BLOCK_INDEX
#define PORT_FIX_BLOCK_INDEX PORT_FIX_SCRATCH_INDEX
#endif
#ifndef PORT_FIX_MMC_INDEX
#define PORT_FIX_MMC_INDEX PORT_FIX_SCRATCH_INDEX
#endif
#endif

#endif /* PORT_FIX_H */
