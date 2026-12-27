/* Other names for what drivers and drivers/core call, so that a test can compile these sources into itself and give
 * them registers, delays and a driver core of its own, whatever else its object set contains. Include it first.
 * drivers와 drivers/core가 호출하는 함수에 다른 이름을 준다. 그러면 객체 집합의 다른 내용과 관계없이 테스트가 이 소스를 직접
 * 컴파일해 자체 레지스터, 지연, 드라이버 코어를 제공할 수 있다. 이 파일을 먼저 포함한다. */
#ifndef DRV_TEST_NAMES_H
#define DRV_TEST_NAMES_H

/* the simulated bus
 * 시뮬레이션 버스 */
#define kw_sim_bus_read         t_bus_read
#define kw_sim_bus_write        t_bus_write
#define kw_arch_busy_wait       t_busy_wait
#define kw_dma_map              t_dma_map
#define kw_dma_unmap            t_dma_unmap
#define kw_dma_sync_for_device  t_dma_sync_for_device
#define kw_dma_sync_for_cpu     t_dma_sync_for_cpu
/* drivers/core/kw_drv_wait.c
 * drivers/core/kw_drv_wait.c의 함수 */
#define kw_reg_poll8            t_reg_poll8
#define kw_reg_poll16           t_reg_poll16
#define kw_reg_poll32           t_reg_poll32
#define kw_reg_read_rep8        t_reg_read_rep8
#define kw_reg_write_rep8       t_reg_write_rep8
#define kw_reg_read_rep32       t_reg_read_rep32
#define kw_reg_write_rep32      t_reg_write_rep32
#define kw_drv_can_block        t_drv_can_block
#define kw_drv_sleep            t_drv_sleep
#define kw_drv_irq_missed       t_drv_irq_missed
#define kw_drv_wait_prepare     t_drv_wait_prepare
#define kw_drv_wait             t_drv_wait
#define kw_drv_wake             t_drv_wake
/* the driver core
 * 드라이버 코어 */
#define kw_driver_register      t_driver_register

#endif /* DRV_TEST_NAMES_H / DRV_TEST_NAMES_H 헤더 가드 끝 */
