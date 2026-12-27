/* An application that uses every call of the SPI bus: what the guard of flash chips costs a board that has none.
 * SPI 버스의 모든 호출을 쓰는 앱이다. 플래시 칩이 없는 보드에서 플래시 보호 기능에 드는 비용을 확인한다. */
#include <kw/drivers/spi.h>
#include <kw/kw.h>

int main(void);

int main(void)
{
    const struct kw_device *bus = kw_dev_find("spi0");
    const struct kw_spi_config cfg = { .hz = 1000000u, .bits = 8 };
    const struct kw_spi_buf buf = { .len = 1 };
    const struct kw_spi_mem_op op = { .opcode = 1 };

    kw_kernel_init();
    (void)kw_dev_init(0);
    (void)kw_dev_init(1);
    if (bus != NULL && kw_spi_transfer(bus, &cfg, &buf, 1) == KW_OK && kw_spi_lock(bus) == KW_OK) {
        (void)kw_spi_transfer_held(bus, &cfg, &buf, 1);
        (void)kw_spi_mem_held(bus, &cfg, &op);
        kw_spi_unlock(bus);
        (void)kw_spi_mem(bus, &cfg, &op);
    }
    kw_kernel_start();
    return 0;
}
