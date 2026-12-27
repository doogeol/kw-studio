/* Driver of the MODEL SPI controller "kw,placeholder-qspi": registers and data.
 *
 * THE REGISTERS DESCRIBE NO REAL CHIP. They are invented for the simulation and stand for the other common kind of
 * controller: a whole command of a memory chip in registers (opcode, address, dummy clocks, length), one data FIFO, one
 * request line to a DMA controller, one interrupt line. It runs memory commands only. A driver for a real controller of this
 * kind keeps the structure of xqspi.c and replaces the registers.
 * 모의 SPI 컨트롤러 "kw,placeholder-qspi" 드라이버의 레지스터와 데이터다. 실제 칩의 레지스터가 아니다. 시뮬레이션을 위해 만든
 * 값으로 또 다른 일반적인 컨트롤러 유형을 나타낸다. 레지스터에 메모리 칩 명령 전체(opcode, 주소, 더미 클록, 길이)를 넣는다.
 * 데이터 FIFO 하나, DMA 컨트롤러 요청선 하나, 인터럽트 선 하나가 있으며 메모리 명령만 실행한다. 같은 유형의 실제 컨트롤러
 * 드라이버는 xqspi.c 구조를 유지하고 레지스터를 교체한다. */
#ifndef DRV_XQSPI_H
#define DRV_XQSPI_H

#include <kw/drivers/spi.h>
#include <kw/dtcfg/xqspi.h>
#include <kw/reg.h>

#ifndef XQSPI_ANY_DMA                       /* comes with the devicetree of an image; a loadable driver works without DMA
                                             * 이미지의 devicetree에서 온다. 적재형 드라이버는 DMA 없이 동작한다. */
#define XQSPI_ANY_DMA 0
#endif
#if XQSPI_ANY_DMA
#include <kw/drivers/spi_dma.h>
#endif

#define XQSPI_CTRL          0x00u           /* RW. Everything but the two interrupt enables changes only while BUSY is 0
                                             * RW. 두 인터럽트 활성화 비트를 제외하면 BUSY가 0일 때만 바꿀 수 있다. */
#define XQSPI_CTRL_EN           KW_BIT(0)
#define XQSPI_CTRL_MODE3        KW_BIT(1)   /* 1: SPI mode 3, 0: mode 0 / 1이면 SPI 모드 3, 0이면 모드 0이다. */
#define XQSPI_CTRL_DONEIE       KW_BIT(4)   /* interrupt while STATUS.DONE / STATUS.DONE인 동안 인터럽트 발생 */
#define XQSPI_CTRL_ERRIE        KW_BIT(5)   /* interrupt while STATUS.ERR / STATUS.ERR인 동안 인터럽트 발생 */
#define XQSPI_CTRL_CS           KW_MASK(10, 8)      /* chip select of the next command; the hardware asserts it, active low
                                                     * 다음 명령의 칩 선택선. 하드웨어가 low로 내려 활성화한다. */
#define XQSPI_CLKDIV        0x04u           /* RW [15:0]: clock rate = input clock / (2 x (CLKDIV + 1))
                                             * RW [15:0]의 클록 속도는 입력 클록 / (2 x (CLKDIV + 1)) */
#define XQSPI_CMD           0x08u           /* RW. Written while BUSY is 0, but for ABORT
                                             * RW. ABORT를 제외하면 BUSY가 0일 때만 쓴다. */
#define XQSPI_CMD_OPCODE        KW_MASK(7, 0)       /* always on one line / 항상 한 선을 쓴다. */
#define XQSPI_CMD_ADDRLEN       KW_MASK(9, 8)       /* 0 no address, 1 three bytes, 2 four
                                                     * 0은 주소 없음, 1은 3바이트, 2는 4바이트 */
#define XQSPI_CMD_ALINES        KW_MASK(11, 10)     /* lines of address and dummy clocks: 0 one, 1 two, 2 four
                                                     * 주소와 더미 클록의 선 수. 0은 한 선, 1은 두 선, 2는 네 선 */
#define XQSPI_CMD_DLINES        KW_MASK(13, 12)     /* lines of the data, the same way / 같은 방식으로 지정하는 데이터 선 수 */
#define XQSPI_CMD_DIROUT        KW_BIT(14)  /* 1: the data go to the chip / 1이면 데이터를 칩으로 보낸다. */
#define XQSPI_CMD_DUMMY         KW_MASK(20, 16)     /* clocks. The address lines are high during the first two, then released
                                                     * 클록 수. 처음 두 클록 동안 주소선을 high로 유지하고 이후 놓는다. */
#define XQSPI_CMD_ABORT         KW_BIT(30)  /* written alone: a command ends at once, without DONE; the chip select is released
                                             * and the FIFO is emptied
                                             * 이 비트만 쓰면 명령이 DONE 없이 즉시 끝나고 칩 선택선을 놓으며 FIFO를 비운다. */
#define XQSPI_CMD_GO            KW_BIT(31)  /* starts: select, opcode, address, dummy clocks, LEN data bytes, release
                                             * 시작하면 칩 선택, opcode, 주소, 더미 클록, LEN바이트 데이터, 선택 해제 순으로
                                             * 처리한다. */
#define XQSPI_ADDR          0x0Cu           /* RW, while BUSY is 0. Most significant byte first on the wire
                                             * BUSY가 0인 동안 RW. 선로에 최상위 바이트부터 보낸다. */
#define XQSPI_LEN           0x10u           /* RW, while BUSY is 0. Data bytes; 0: no data phase
                                             * BUSY가 0인 동안 RW. 데이터 바이트 수이며 0이면 데이터 단계가 없다. */
#define XQSPI_DATA          0x14u           /* the FIFO; accesses of 32 bits, or of one byte. Read: from the chip; write: to it.
                                             * The clock pauses while the FIFO is full (in) or empty (out)
                                             * FIFO에 32비트 또는 한 바이트씩 접근한다. 읽기는 칩에서 받고 쓰기는 칩으로
                                             * 보낸다. 수신 중 FIFO가 차거나 송신 중 비면 클록이 멈춘다. */
#define XQSPI_STATUS        0x18u
#define XQSPI_STATUS_BUSY       KW_BIT(0)   /* a command is on the wire / 선로에서 명령을 전송하고 있다. */
#define XQSPI_STATUS_DONE       KW_BIT(1)   /* W1C: the command has ended on the wire / W1C. 선로에서 명령을 마쳤다. */
#define XQSPI_STATUS_ERR        KW_BIT(2)   /* W1C: DATA read while empty or written while full, by the CPU or by DMA. The command
                                             * has ended as by ABORT
                                             * W1C. CPU나 DMA가 FIFO가 비었는데 DATA를 읽었거나 가득 찼는데 썼다. 명령은 ABORT
                                             * 때처럼 끝났다. */
#define XQSPI_STATUS_RXNE       KW_BIT(3)   /* the FIFO is not empty / FIFO가 비어 있지 않다. */
#define XQSPI_STATUS_TXNF       KW_BIT(4)   /* the FIFO is not full / FIFO가 가득 차지 않았다. */
#define XQSPI_STATUS_LVL        KW_MASK(13, 8)      /* bytes in the FIFO / FIFO에 든 바이트 수 */
#define XQSPI_FIFOCFG       0x1Cu           /* RW / 읽기와 쓰기(RW) */
#define XQSPI_FIFOCFG_THR       KW_MASK(5, 0)       /* the request rises with so many bytes in the FIFO (in), or with room for so many
                                             * while the command runs and wants bytes (out)
                                                     * 수신 시 FIFO에 이만큼의 바이트가 있으면 요청을 올린다. 송신 시 명령 실행
                                                     * 중 데이터가 필요하고 이만큼의 자리가 있으면 요청을 올린다. */
#define XQSPI_FIFOCFG_DMAEN     KW_BIT(16)
#define XQSPI_CAPS          0x20u           /* RO: what this instance has / RO. 이 인스턴스가 갖춘 기능 */
#define XQSPI_CAPS_DEPTH        KW_MASK(7, 0)       /* bytes in the FIFO: 4 to 32 / FIFO의 바이트 수(4~32) */
#define XQSPI_CAPS_LINES        KW_MASK(9, 8)       /* the most data lines, as in CMD.DLINES
                                                     * 최대 데이터 선 수. CMD.DLINES와 같은 형식 */

struct xqspi_data {
    struct kw_spi_bus bus;                  /* first: the class part / 맨 앞에 클래스 부분을 둔다. */
#if XQSPI_ANY_DMA
    struct kw_spi_dma dma;
    kw_drv_spin_t lock;                     /* the handler against the end of a failed command and against suspend: CTRL,
                                             * STATUS.ERR, the wake-up and `on`
                                             * 핸들러와 실패한 명령의 종료 처리나 suspend의 동시 접근을 막는다. CTRL,
                                             * STATUS.ERR, 깨우기와 `on`을 보호한다. */
#endif
    uint32_t ctrl;                          /* CTRL for the configuration in force / 현재 설정의 CTRL */
    uint32_t byte_us;                       /* longest time of one byte at the rate in force: 100 us and twice its own
                                             * 현재 속도에서 한 바이트의 최대 시간. 100 us에 한 바이트 시간의 두 배를 더한다. */
    uint8_t depth;                          /* bytes in the FIFO / FIFO에 든 바이트 수 */
    uint8_t lines;                          /* CAPS.LINES / CAPS.LINES 값 */
    uint8_t on;                             /* the clock of the controller is on / 컨트롤러의 클록이 켜져 있다. */
};

#endif /* DRV_XQSPI_H / DRV_XQSPI_H 헤더 가드 */
