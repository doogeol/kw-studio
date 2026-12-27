/* Driver of the MODEL SPI controller "kw,placeholder-spi": registers and data.
 *
 * THE REGISTERS DESCRIBE NO REAL CHIP. They are invented for the simulation and stand for the common kind of controller: a
 * shift register between a transmit and a receive FIFO, chip select under software control, two request lines to a DMA
 * controller, no interrupt line. A driver for a real controller of this kind keeps the structure of xspi.c and replaces the
 * registers.
 * 모의 SPI 컨트롤러 "kw,placeholder-spi" 드라이버의 레지스터와 데이터다. 실제 칩의 레지스터가 아니다. 시뮬레이션용으로 만든
 * 일반적인 컨트롤러 형태다. 송신과 수신 FIFO 사이에 시프트 레지스터가 있고 소프트웨어가 칩 선택선을 제어한다. DMA 컨트롤러로
 * 가는 요청선은 두 개이며 인터럽트 선은 없다. 이 유형의 실제 컨트롤러 드라이버는 xspi.c의 구조를 유지하고 레지스터를 바꾼다. */
#ifndef DRV_XSPI_H
#define DRV_XSPI_H

#include <kw/drivers/spi.h>
#include <kw/dtcfg/xspi.h>
#include <kw/reg.h>

#ifndef XSPI_ANY_DMA                        /* comes with the devicetree of an image; a loadable driver works without DMA
                                             * 이미지의 devicetree에서 온다. 적재형 드라이버는 DMA 없이 동작한다. */
#define XSPI_ANY_DMA 0
#endif
#if XSPI_ANY_DMA
#include <kw/drivers/spi_dma.h>
#endif

#define XSPI_CTRL           0x00u           /* RW. The bits below LINES change only while CSON is 0, LINES to RXDIS only while
                                             * BUSY is 0
                                             * RW. LINES 아래 비트는 CSON이 0일 때만, LINES부터 RXDIS까지는 BUSY가 0일 때만
                                             * 바꾼다. */
#define XSPI_CTRL_EN            KW_BIT(0)   /* 0: the FIFOs are emptied, the shift register stops, the request lines are low
                                             * 0이면 FIFO를 비우고 시프트 레지스터를 멈추며 요청선은 low가 된다. */
#define XSPI_CTRL_CPHA          KW_BIT(1)
#define XSPI_CTRL_CPOL          KW_BIT(2)
#define XSPI_CTRL_LSBF          KW_BIT(3)   /* lowest bit first; one line only
                                             * 최하위 비트부터 보낸다. 단일 선에서만 가능하다. */
#define XSPI_CTRL_CSHIGH        KW_BIT(4)   /* the line that CS names is active high; the others stay as they are
                                             * CS가 지정한 선은 high에서 활성화하고 나머지는 그대로 둔다. */
#define XSPI_CTRL_CS            KW_MASK(10, 8)      /* number of the chip select line / 칩 선택선 번호 */
#define XSPI_CTRL_LINES         KW_MASK(13, 12)     /* data lines: 0 one (out and in at the same time), 1 two, 2 four (one way)
                                                     * 데이터 선 수. 0은 한 선(동시 송수신), 1은 두 선, 2는 네 선(단방향) */
#define XSPI_CTRL_DIROUT        KW_BIT(14)  /* with two or four lines. 1: they carry what is sent, nothing is received. 0: they are
                                             * sampled, and a byte written to DATA only makes the clocks for one byte
                                             * 2선 또는 4선일 때 적용한다. 1이면 송신 데이터만 보내고 받지 않는다. 0이면 선을
                                             * 샘플링하고 DATA에 한 바이트를 쓰면 한 바이트 분량의 클록만 만든다. */
#define XSPI_CTRL_RXDIS         KW_BIT(15)  /* received bytes are dropped; only with CAPS.RXDIS
                                             * 수신 바이트를 버린다. CAPS.RXDIS가 있을 때만 가능하다. */
#define XSPI_CTRL_CSON          KW_BIT(16)  /* the chip select is asserted while this is 1 / 이 값이 1인 동안 칩을 선택한다. */
#define XSPI_CLKDIV         0x04u           /* RW [15:0]: clock rate = input clock / (2 x (CLKDIV + 1))
                                             * RW [15:0]의 클록 속도는 입력 클록 / (2 x (CLKDIV + 1)) */
#define XSPI_DATA           0x08u           /* accesses of 32 bits, or of one byte. Write: to the transmit FIFO, which must not be
                                             * full; read: from the receive FIFO, which must not be empty
                                             * 32비트 또는 한 바이트씩 접근한다. 쓰기는 송신 FIFO에 자리가 있어야 하며 읽기는
                                             * 수신 FIFO가 비어 있지 않아야 한다. */
#define XSPI_STATUS         0x0Cu           /* RO but for RXOVR / RXOVR를 제외하면 RO다. */
#define XSPI_STATUS_BUSY        KW_BIT(0)   /* a byte is on the wire or in the transmit FIFO
                                             * 선로 또는 송신 FIFO에 바이트가 있다. */
#define XSPI_STATUS_RXVALID     KW_BIT(1)   /* the receive FIFO is not empty / 수신 FIFO에 데이터가 있다. */
#define XSPI_STATUS_TXNF        KW_BIT(2)   /* the transmit FIFO is not full / 송신 FIFO에 빈자리가 있다. */
#define XSPI_STATUS_RXOVR       KW_BIT(3)   /* W1C: a byte came in with the receive FIFO full and is lost
                                             * W1C. 수신 FIFO가 가득 차서 들어온 바이트를 잃었다. */
#define XSPI_STATUS_RXLVL       KW_MASK(13, 8)      /* bytes in the receive FIFO / 수신 FIFO에 든 바이트 수 */
#define XSPI_STATUS_TXLVL       KW_MASK(21, 16)     /* bytes in the transmit FIFO / 송신 FIFO에 든 바이트 수 */
#define XSPI_FIFOCFG        0x10u           /* RW. One write may set thresholds and enables. They act on the request lines only
                                             * RW. 쓰기 한 번으로 임계값과 활성화 비트를 설정할 수 있다. 요청선에만 영향을
                                             * 준다. */
#define XSPI_FIFOCFG_RXTHR      KW_MASK(5, 0)       /* the receive request rises with so many bytes in the FIFO
                                                     * FIFO에 이만큼의 바이트가 있으면 수신 요청을 올린다. */
#define XSPI_FIFOCFG_TXTHR      KW_MASK(13, 8)      /* the transmit request rises with room for so many
                                                     * 이만큼의 빈자리가 있으면 송신 요청을 올린다. */
#define XSPI_FIFOCFG_RXDMAEN    KW_BIT(16)
#define XSPI_FIFOCFG_TXDMAEN    KW_BIT(17)
#define XSPI_CAPS           0x14u           /* RO: what this instance has / RO. 이 인스턴스가 갖춘 기능 */
#define XSPI_CAPS_DEPTH         KW_MASK(7, 0)       /* bytes in each FIFO: 4 to 32 / 각 FIFO의 바이트 수(4~32) */
/* [15:8] of CAPS as in xspi_data.caps.
 * xspi_data.caps 형식으로 나타낸 CAPS의 [15:8] */
#define XSPI_CAPS_LINES         0x3u        /* the most data lines, as in CTRL.LINES
                                             * 최대 데이터 선 수. CTRL.LINES와 같은 형식 */
#define XSPI_CAPS_RXDIS         0x4u        /* CTRL.RXDIS exists / CTRL.RXDIS가 있다. */

struct xspi_data {
    struct kw_spi_bus bus;                  /* first: the class part / 맨 앞에 클래스 부분을 둔다. */
#if XSPI_ANY_DMA
    struct kw_spi_dma dma;
#endif
    uint32_t ctrl;                          /* CTRL for the configuration in force, chip select released
                                             * 현재 설정의 CTRL. 칩 선택선은 놓은 상태다. */
    uint32_t byte_us;                       /* longest time of one byte at the rate in force: 100 us and twice its own
                                             * 현재 속도에서 한 바이트의 최대 시간. 100 us에 한 바이트 시간의 두 배를 더한다. */
    uint8_t depth;                          /* bytes in each FIFO / 각 FIFO의 바이트 수 */
    uint8_t caps;                           /* XSPI_CAPS_LINES, XSPI_CAPS_RXDIS / XSPI_CAPS_LINES, XSPI_CAPS_RXDIS 값 */
    uint8_t on;                             /* the clock of the controller is on / 컨트롤러의 클록이 켜져 있다. */
};

#endif /* DRV_XSPI_H / DRV_XSPI_H 헤더 가드 */
