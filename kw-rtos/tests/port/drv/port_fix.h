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
 *   PORT_FIX_ABSENT_CLOCK   1: a simulator, whose time nobody can measure; time.clock is skipped with code 2, not 3
 * 보드가 port_drv의 드라이버 항목과 port_conf의 time.clock에 제공하는 정보다. boards/<board>/port_fixture.h나 기반 보드의 같은
 * 파일에서 아래 이름을 정의한다. 어느 항목이든 생략할 수 있고 필요한 값이 없으면 해당 테스트는 코드 4로 건너뛴다. 장치는
 * &kw_dev_uart1이나 KW_DT_ALIAS_TEST_UART처럼 devicetree 레이블 또는 별칭으로 지정한다. 저장장치에 쓰려면 빈 파티션이
 * 필요하다. PORT_FIX_UART_LOOPBACK은 콘솔 이외의 직렬 장치로 TX와 RX를 연결한다. PORT_FIX_I2C_BUS는 I2C 버스,
 * PORT_FIX_I2C_ADDR은 응답하며 읽어도 동작에 영향이 없는 장치 주소, PORT_FIX_I2C_REG는 8비트 주소의 레지스터,
 * PORT_FIX_I2C_VALUE는 그 값이다. 값을 생략하면 변하지 않는 값이면 된다. PORT_FIX_SPMI_BUS는 SPMI 버스, PORT_FIX_SPMI_SID는
 * PMIC의 슬레이브 ID, PORT_FIX_SPMI_REG는 레지스터 주소, PORT_FIX_SPMI_VALUE는 그 값이다. 생략하면 어떤 값도 된다.
 * PORT_FIX_NOR_JEDEC은 첫 플래시의 JEDEC ID로 maker << 16 | type << 8 | capacity다. PORT_FIX_SCRATCH_INDEX는 내용을 지워도
 * 되는 파티션의 kw,index다. 장치가 속한 클래스의 항목이 사용한다. 저장장치 클래스가 여러 개면 PORT_FIX_FLASH_INDEX,
 * PORT_FIX_BLOCK_INDEX, PORT_FIX_MMC_INDEX로 각각 지정한다. PORT_FIX_WDT_MAY_RESET이 1이면 보드가 워치독으로 리셋될 수 있다.
 * 생략하면 wdt.reset을 코드 3으로 건너뛴다. 코드 4로 건너뛴 항목이 있으면 보드는 레벨 4에 도달하지 못한다. 장치는 있지만
 * 필요한 조건을 제공할 수 없는 보드는 PORT_FIX_ABSENT_SERIAL, _I2C, _FLASH, _BLOCK, _MMC, _SPMI, _WATCHDOG 중 해당 항목을 1로
 * 두고 옆에 이유를 주석으로 단다. 이때는 코드 2로 건너뛰고 인정받는다. 시간을 잴 수 없는 시뮬레이터에서
 * PORT_FIX_ABSENT_CLOCK을 1로 두면 time.clock을 코드 3 대신 2로 건너뛴다. */
#ifndef PORT_FIX_H
#define PORT_FIX_H
#include "devicetree_generated.h"

#ifdef PORT_FIXTURE_H                   /* path of the file, from the build / 빌드에서 받은 파일 경로 */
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
#define PORT_FIX_SCRATCH_INDEX 0u       /* no partition has it / 어느 파티션에도 없는 값 */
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

#endif /* PORT_FIX_H / PORT_FIX_H 헤더 가드 */
