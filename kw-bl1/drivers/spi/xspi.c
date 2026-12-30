/* kw-bl1: driver "xspi", class spi, for a PLACEHOLDER SPI controller: the real IP is unknown, the registers are invented:
 * control at 0 (bit 0 on, bit 16 chip select active; mode 0, one data line and chip select 0 are zeros), clock divider at 4, data
 * at 8, status at 12 (bit 0 = busy, bit 1 = a byte came in). It has FIFOs and request lines for DMA; BL1 sends one byte at a time and
 * takes the byte that came in before the next. A real controller gets a driver of its own beside this one.
 * kw-bl1의 spi 클래스 드라이버 "xspi"는 가상 SPI 컨트롤러용이다. 실제 IP는 알려지지 않아 레지스터를 가정했다. 오프셋 0은
 * 제어(비트 0은 켜기, 비트 16은 칩 선택 활성화, 모드 0과 데이터 선 하나, 칩 선택 0은 모두 0), 4는 클록 분주기, 8은 데이터,
 * 12는 상태(비트 0은 사용 중, 비트 1은 한 바이트 수신)다. FIFO와 DMA 요청 선이 있지만 BL1은 한 번에 한 바이트를 보내고 받은
 * 바이트를 읽은 뒤 다음 바이트를 보낸다. 실제 컨트롤러는 이 드라이버 옆에 전용 드라이버를 추가한다. */
#include <kw/driver.h>
#include <kw/drivers/spi.h>

enum { CTRL = 0, CLKDIV = 4, DATA = 8, STATUS = 12 };
#define CTRL_EN    1u                   /* 0: the FIFOs are emptied, a byte on the wire stops, the chip select is released
                                         * 0이면 FIFO를 비우고 선에서 전송 중인 바이트를 중단하고 칩 선택을 해제한다. */
#define CTRL_CSON  0x10000u
#define ST_BUSY    1u
#define ST_RXVALID 2u

static void xspi_init(const struct kw_device *dev)
{
    const struct xspi_cfg *c = dev->cfg;

    wr32(c->base + CTRL, 0);
    wr32(c->base + CLKDIV, c->div);
    wr32(c->base + CTRL, CTRL_EN);
}

static void xspi_cs(const struct kw_device *dev, uint32_t on)
{
    const struct xspi_cfg *c = dev->cfg;

    wr32(c->base + CTRL, on ? CTRL_EN | CTRL_CSON : CTRL_EN);
}

static uint32_t xspi_xfer(const struct kw_device *dev, uint32_t tx)
{
    const struct xspi_cfg *c = dev->cfg;
    uint32_t n = TMO(10);

    wr32(c->base + DATA, tx & 0xFFu);
    while ((rd32(c->base + STATUS) & (ST_BUSY | ST_RXVALID)) != ST_RXVALID) {   /* the wire is idle after every byte, so the
         * 바이트마다 전송이 끝나면 선이 유휴 상태가 된다. */
        kw_wdt_feed();                                                          /* chip select may change at any time
             * 따라서 언제든 칩 선택을 바꿀 수 있다. */
        if (!--n) {
            wr32(c->base + CTRL, 0);    /* the only way to stop a byte that hangs
                                         * 멈춰 버린 바이트 전송을 중단하는 유일한 방법 */
            return KW_SPI_TIMEOUT;
        }
    }
    return rd32(c->base + DATA) & 0xFFu;
}

const struct kw_spi_ops xspi_api = {
    .init = xspi_init,
    .cs = xspi_cs,
    .xfer = xspi_xfer,
};
