/* kw-rom: SPI controller, PLACEHOLDER: the real IP is unknown and the registers are invented. A driver for the real
 * controller replaces this file; include/kw/drivers/spi.h says what the ROM relies on. The unit has FIFOs, more data lines and
 * request lines for DMA: the ROM sends one byte at a time on one line and takes the byte that came in before the next. */
#include <kw/driver.h>
#include <kw/drivers/spi.h>

enum { CTRL = 0x00, CLKDIV = 0x04, DATA = 0x08, STATUS = 0x0C };        /* a write to DATA starts one byte
     * DATA에 쓰면 한 바이트 전송을 시작한다 */
#define CTRL_EN    1u                   /* 0: FIFOs empty, shift register stopped. Mode 0 and chip select 0 are zeros of CTRL
                                         * 0이면 FIFO들이 비고 시프트 레지스터가 정지한다. CTRL에서 모드 0과 칩 선택 0은 모두
                                         * 0이다. */
#define CTRL_CSON  0x10000u             /* chip select active / 칩 선택 활성화 */
#define ST_BUSY    1u                   /* a byte is on the wire or waits for it / 바이트 하나가 전송 중이거나 전송을 기다린다 */
#define ST_RXVALID 2u                   /* DATA holds what came in / DATA에 수신한 값이 들어 있다 */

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
    uint32_t base = c->base, ms, n;

    wr32(base + DATA, tx & 0xFFu);
    for (ms = 10; ms; ms--) {
        kw_wdt_feed();                  /* once for each byte and each millisecond, not between two polls: a byte takes few
                                         * 바이트마다, 밀리초마다 한 번씩 처리하며 두 폴링 사이에는 호출하지 않는다. 한
                                         * 바이트에 몇 */
        for (n = KW_POLLS_PER_MS; n; n--)       /* clocks, and a call there would make the read of an image slower
                                                 * 클럭밖에 걸리지 않아 거기서 호출하면 이미지 읽기가 느려진다 */
            if ((rd32(base + STATUS) & (ST_BUSY | ST_RXVALID)) == ST_RXVALID)   /* so the wire is idle after every byte:
                 * 따라서 바이트마다 전송 뒤 회선이 유휴 상태가 되어 */
                return rd32(base + DATA) & 0xFFu;                               /* the chip select may change at any time
                     * 언제든 칩 선택을 바꿀 수 있다 */
    }
    wr32(base + CTRL, 0);               /* the only way to stop a byte that hangs; it releases the chip select, too
                                         * 멈춘 바이트 전송을 중단할 유일한 방법이다. 칩 선택도 해제한다. */
    return KW_SPI_TIMEOUT;
}

const struct kw_spi_ops xspi_api = { .init = xspi_init, .cs = xspi_cs, .xfer = xspi_xfer };
