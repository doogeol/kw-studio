/* What the models of host/drv.overlay.dts offer the driver items, as a board says it in its port_fixture.h.
 * host/drv.overlay.dts의 모델이 드라이버 항목에 제공하는 정보를 보드의 port_fixture.h 형식으로 적었다. */
#define PORT_FIX_UART_LOOPBACK  (&kw_dev_uart0)
#define PORT_FIX_I2C_BUS        (&kw_dev_i2c0)
#define PORT_FIX_I2C_ADDR       0x50u
#define PORT_FIX_I2C_REG        0x07u
#define PORT_FIX_I2C_VALUE      0xA5u
#define PORT_FIX_SPMI_BUS       (&kw_dev_spmi0)
#define PORT_FIX_SPMI_SID       2u
#define PORT_FIX_SPMI_REG       0x10u
#define PORT_FIX_SPMI_VALUE     0x3Cu
#define PORT_FIX_NOR_JEDEC      0xEF4016u
#define PORT_FIX_FLASH_INDEX    8u
#define PORT_FIX_BLOCK_INDEX    9u
#define PORT_FIX_MMC_INDEX      10u
#define PORT_FIX_WDT_MAY_RESET  1
