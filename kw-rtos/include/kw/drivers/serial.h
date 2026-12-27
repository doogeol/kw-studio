/**
 * @file
 * \~english @brief Class "serial" (KW_CLASS_SERIAL): asynchronous serial ports (UARTs).
 *
 *           Consumers call kw_serial_*(). The class core, drivers/serial/serial_core.c, holds the lock of the port, the optional
 *           receive and transmit rings and the receive callback; a driver only moves bytes between a buffer and its FIFOs.
 *
 *           Rings: KW_CFG_SERIAL_RX_RING and KW_CFG_SERIAL_TX_RING bytes in every port, 0 = none. Nobody starts or stops a port:
 *           with a receive ring it receives from its probe on, without one into its hardware FIFO, and with a receive callback
 *           the bytes go there. A byte is delivered to exactly one reader; which one, when two threads read one port, is not
 *           defined.
 *
 *           Contexts in the comments are those of kw/device.h. The console (kw/console.h) and the stream of a shell
 *           (kw/serial_shell.h) are made of these calls.
 * \~korean  @brief 비동기 직렬 포트(UART) 클래스 "serial"(KW_CLASS_SERIAL).
 *           사용자는 kw_serial_*()를 호출한다. 클래스 코어(drivers/serial/serial_core.c)는 포트 락, 선택적인 수신·송신 링과 수신
 *           콜백을 관리한다. 드라이버는 버퍼와 FIFO 사이에서 바이트만 옮긴다. 각 포트의 링 크기는 KW_CFG_SERIAL_RX_RING과
 *           KW_CFG_SERIAL_TX_RING바이트다. 0이면 없다. 포트를 따로 시작하거나 정지할 필요가 없다. 수신 링이 있으면 probe 시점부터
 *           거기에 받고 없으면 하드웨어 FIFO에 받는다. 수신 콜백이 있으면 그쪽에 전달한다. 한 바이트는 읽는 쪽 하나에만 전달한다.
 *           두 스레드가 같은 포트를 읽을 때 어느 쪽이 받을지는 정해져 있지 않다. 주석의 호출 문맥은 kw/device.h를 따른다.
 *           콘솔(kw/console.h)과 셸 스트림(kw/serial_shell.h)은 이 호출들로 구현한다.
 */
#ifndef KW_DRIVERS_SERIAL_H
#define KW_DRIVERS_SERIAL_H

#include <stdint.h>
#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/kw.h>
#include <kw/linker.h>

#if KW_CFG_DRIVER_MODEL

/* ---- line settings --------------------------------------------------------------------------------
 * 회선 설정 */
/**
 * \~english @brief Settings of the line: 8 bytes, no padding.
 * \~korean  @brief 회선 설정.
 *           패딩 없이 8바이트
 */
struct kw_uart_config {
    uint32_t baud;                  /**<
         * \~english @brief bits per second
         * \~korean  @brief 초당 비트 수
         */
    uint8_t  data_bits;             /**<
         * \~english @brief 5 to 8; every driver supports 8
         * \~korean  @brief 5~8비트.
         *           모든 드라이버가 8비트를 지원한다.
         */
    uint8_t  parity;                /**<
         * \~english @brief KW_UART_PARITY_*
         * \~korean  @brief KW_UART_PARITY_* 패리티
         */
    uint8_t  stop_bits;             /**<
         * \~english @brief 1 or 2
         * \~korean  @brief 1 또는 2
         */
    uint8_t  flow;                  /**<
         * \~english @brief KW_UART_FLOW_*
         * \~korean  @brief KW_UART_FLOW_* 흐름 제어
         */
};
#define KW_UART_PARITY_NONE 0u
#define KW_UART_PARITY_ODD  1u
#define KW_UART_PARITY_EVEN 2u
#define KW_UART_FLOW_NONE   0u
#define KW_UART_FLOW_RTSCTS 1u      /**<
     * \~english @brief the hardware stops the transmitter while the other side does not want bytes
     * \~korean  @brief 상대가 데이터를 받지 않으려는 동안 하드웨어가 송신기를 멈춘다.
     */

/**
 * \~english @brief Receive status of one byte: *status of fifo_read(), last argument of the receive callback.
 * \~korean  @brief 한 바이트의 수신 상태.
 *           fifo_read()의 *status이자 수신 콜백의 마지막 인자다.
 */
#define KW_UART_RX_FRAME    0x01u   /**<
     * \~english @brief framing error
     * \~korean  @brief 프레이밍 오류
     */
#define KW_UART_RX_PARITY   0x02u   /**<
     * \~english @brief parity error
     * \~korean  @brief 패리티 오류
     */
#define KW_UART_RX_BREAK    0x04u   /**<
     * \~english @brief break condition (the byte is 0)
     * \~korean  @brief 브레이크 상태(바이트 값은 0)
     */
#define KW_UART_RX_OVERRUN  0x08u   /**<
     * \~english @brief at least one byte before this one was lost in the hardware
     * \~korean  @brief 이 바이트 전에 하드웨어에서 최소 한 바이트를 잃었다.
     */

/**
 * \~english @brief Error counters of a port since its probe, never cleared: 8 bytes.
 *           They stop at 65535.
 * \~korean  @brief probe 이후의 포트 오류 카운터.
 *           8바이트이며 초기화하지 않고 65535에서 멈춘다.
 */
struct kw_uart_stats {
    uint16_t rx_overruns;           /**<
         * \~english @brief times the hardware reported lost bytes (KW_UART_RX_OVERRUN)
         * \~korean  @brief 하드웨어가 바이트 손실을 보고한 횟수(KW_UART_RX_OVERRUN)
         */
    uint16_t rx_dropped;            /**<
         * \~english @brief bytes lost because the receive ring was full
         * \~korean  @brief 수신 링이 가득 차서 잃은 바이트 수
         */
    uint16_t rx_errors;             /**<
         * \~english @brief bytes with a framing or parity error, and breaks
         * \~korean  @brief 프레이밍 또는 패리티 오류가 있는 바이트 수와 브레이크 수
         */
    uint16_t reserved;              /**<
         * \~english @brief 0
         * \~korean  @brief 값은 0
         */
};

/* ---- operations of a serial driver ----------------------------------------------------------------
 * 직렬 드라이버의 연산 */
/**
 * \~english @brief The first three are mandatory ("mandatory-ops": 3 in classes.json).
 *           The class core calls every operation with the port lock held, so interrupts are masked: none may wait or take a lock.
 *           Holding the lock makes a status check and the data access behind it one step, whoever else uses the port. Only the
 *           fault output (kw/console.h) calls fifo_fill() and tx_irq() without the lock.
 * \~korean  @brief 앞의 세 연산은 필수다(classes.json의 "mandatory-ops"는 3).
 *           클래스 코어가 포트 락을 잡고 인터럽트를 마스킹한 채 각 연산을 호출하므로 어느 연산도 기다리거나 락을 잡으면 안 된다.
 *           락을 잡으면 누가 포트를 함께 쓰더라도 상태 확인과 이어지는 데이터 접근이 한 단계로 처리된다. 폴트
 *           출력(kw/console.h)만 락 없이 fifo_fill()과 tx_irq()를 호출한다.
 */
struct kw_serial_ops {
    /**
     * \~english @brief Puts bytes into the transmit FIFO while it has room.
     *           Returns how many (0: no room).
     * \~korean  @brief 송신 FIFO에 빈자리가 있는 동안 바이트를 넣고 넣은 수를 반환한다(자리가 없으면 0).
     */
    uint32_t (*fifo_fill)(const struct kw_device *dev, const uint8_t *buf, uint32_t len);
    /**
     * \~english @brief Takes bytes out of the receive FIFO until it is empty, `len` is reached or a byte came with a KW_UART_RX_*
     *           flag: that byte is the last one stored, and *status holds its flags (else 0).
     *           Returns how many.
     * \~korean  @brief 수신 FIFO가 비거나 `len`바이트를 읽거나 KW_UART_RX_* 플래그가 있는 바이트가 나올 때까지 꺼낸다.
     *           플래그가 있으면 해당 바이트까지 저장하고 *status에 그 플래그를 넣는다(없으면 0). 꺼낸 바이트 수를 반환한다.
     */
    uint32_t (*fifo_read)(const struct kw_device *dev, uint8_t *buf, uint32_t len, uint32_t *status);
    /**
     * \~english @brief Applies line settings.
     *           KW_OK; KW_ENOTSUP: a setting that the hardware lacks; KW_EINVAL: baud 0 or not reachable within 3 %. After an
     *           error the old settings are still in force.
     * \~korean  @brief 회선 설정을 적용한다.
     *           성공은 KW_OK, 하드웨어가 지원하지 않는 설정은 KW_ENOTSUP, baud가 0이거나 오차 3 % 이내로 맞출 수 없으면
     *           KW_EINVAL이다. 오류가 나면 이전 설정을 유지한다.
     */
    int  (*configure)(const struct kw_device *dev, const struct kw_uart_config *cfg);
    /**
     * \~english @brief Optional, all three or none: hardware without interrupts has none.
     * \~korean  @brief 선택 사항.
     *           세 연산을 모두 제공하거나 모두 생략한다. 인터럽트가 없는 하드웨어는 제공하지 않는다.
     */
    void (*rx_irq)(const struct kw_device *dev, int on);        /**<
         * \~english @brief on != 0: the handler is entered while received bytes wait
         * \~korean  @brief on != 0이면 수신한 바이트가 대기 중일 때 핸들러를 실행한다.
         */
    void (*tx_irq)(const struct kw_device *dev, int on);        /**<
         * \~english @brief on != 0: ...
         *           while the transmit FIFO has room
         * \~korean  @brief on != 0이면 송신 FIFO에 자리가 있을 때 핸들러를 실행한다.
         */
    int  (*tx_idle)(const struct kw_device *dev);               /**<
         * \~english @brief 1: transmit FIFO and shift register are empty, else 0
         * \~korean  @brief 송신 FIFO와 시프트 레지스터가 모두 비면 1, 아니면 0
         */
};

/**
 * \~english @brief Bytes that move in one hold of the port lock: the length of the stretch with masked interrupts.
 * \~korean  @brief 포트 락을 한 번 잡고 옮길 바이트 수.
 *           인터럽트를 연속으로 마스킹할 시간을 정한다.
 */
#define KW_SERIAL_BURST 16u

#ifndef KW_MODULE_BUILD
/**
 * \~english @brief Controller calls, for the class core and the fault output only: one jump each, contracts as in the table
 *           above.
 *           The last three only on a port with KW_SERIAL_PF_IRQ.
 * \~korean  @brief 클래스 코어와 폴트 출력 전용 컨트롤러 호출.
 *           각각 한 번 분기하며 규약은 위 표와 같다. 마지막 세 연산은 KW_SERIAL_PF_IRQ가 있는 포트에서만 쓴다.
 */
static inline __attribute__((always_inline)) uint32_t kw_uart_fifo_fill(const struct kw_device *dev, const uint8_t *buf,
                                                                        uint32_t len)
{
    return KW_API(dev, struct kw_serial_ops)->fifo_fill(dev, buf, len);
}
static inline __attribute__((always_inline)) uint32_t kw_uart_fifo_read(const struct kw_device *dev, uint8_t *buf,
                                                                        uint32_t len, uint32_t *status)
{
    return KW_API(dev, struct kw_serial_ops)->fifo_read(dev, buf, len, status);
}
static inline __attribute__((always_inline)) int kw_uart_configure(const struct kw_device *dev, const struct kw_uart_config *cfg)
{
    return KW_API(dev, struct kw_serial_ops)->configure(dev, cfg);
}
static inline __attribute__((always_inline)) void kw_uart_rx_irq(const struct kw_device *dev, int on)
{
    KW_API(dev, struct kw_serial_ops)->rx_irq(dev, on);
}
static inline __attribute__((always_inline)) void kw_uart_tx_irq(const struct kw_device *dev, int on)
{
    KW_API(dev, struct kw_serial_ops)->tx_irq(dev, on);
}
static inline __attribute__((always_inline)) int kw_uart_tx_idle(const struct kw_device *dev)
{
    return KW_API(dev, struct kw_serial_ops)->tx_idle(dev);
}
#endif

/* ---- class part of a port -------------------------------------------------------------------------
 * 포트에서 클래스가 관리하는 부분 */
/**
 * \~english @brief Receive callback: gets every received byte, `status` = KW_UART_RX_* of this byte.
 *           Interrupt context, no lock held; all handlers of one priority level share a small stack: store the byte and return.
 *           It must not call kw_serial_set_rx_callback(). arg: as given with the function.
 * \~korean  @brief 수신 콜백.
 *           모든 수신 바이트를 받으며 `status`는 그 바이트의 KW_UART_RX_* 값이다. 인터럽트 문맥에서 락 없이 실행한다. 같은
 *           우선순위의 핸들러들이 작은 스택 하나를 공유하므로 바이트만 저장하고 반환한다. kw_serial_set_rx_callback()을 호출하면
 *           안 된다. arg는 함수와 함께 등록한 값이다.
 */
typedef void (*kw_serial_rx_cb_t)(void *arg, uint8_t c, uint32_t status);

/**
 * \~english @brief FIRST member of struct <driver>_data of every serial driver; only the class core writes it.
 *           32 bytes without rings; the receive ring adds 48 bytes + its size, the transmit ring 80 bytes + its size.
 * \~korean  @brief 모든 직렬 드라이버의 struct <driver>_data 첫 멤버다.
 *           클래스 코어만 쓴다. 링이 없으면 32바이트다. 수신 링은 48바이트와 링 크기만큼, 송신 링은 80바이트와 링 크기만큼
 *           추가된다.
 */
struct kw_serial_port {
    kw_drv_spin_t  lock;            /**<
         * \~english @brief everything below except tx_lock and panic, and every access to the hardware
         * \~korean  @brief 아래에서 tx_lock과 panic을 제외한 모든 필드와 모든 하드웨어 접근을 보호한다.
         */
    kw_serial_rx_cb_t rx_cb;        /**<
         * \~english @brief NULL: received bytes go to the ring, or wait in the FIFO for a reader
         * \~korean  @brief NULL이면 수신 바이트가 링에 들어가거나 FIFO에서 읽기를 기다린다.
         */
    void    *rx_arg;
    struct kw_uart_config cfg;      /**<
         * \~english @brief settings in force
         * \~korean  @brief 현재 적용된 설정
         */
    uint16_t rx_overruns;           /**<
         * \~english @brief the counters of struct kw_uart_stats
         * \~korean  @brief struct kw_uart_stats의 카운터
         */
    uint16_t rx_dropped;
    uint16_t rx_errors;
    uint8_t  flags;                 /**<
         * \~english @brief KW_SERIAL_PF_*
         * \~korean  @brief KW_SERIAL_PF_* 플래그
         */
    uint8_t  panic;                 /**<
         * \~english @brief 1 while the fault output owns the transmitter.
         *           The fault path stores it without the lock, whose holder may be the faulted code; hence a byte of its own
         * \~korean  @brief 폴트 출력이 송신기를 점유하는 동안 1이다.
         *           락을 잡은 코드에서 폴트가 났을 수 있어 폴트 경로는 락 없이 이 값을 쓴다. 그래서 별도의 바이트를 둔다.
         */
    uint8_t  tx_wait;               /**<
         * \~english @brief a writer waits for room in the transmit ring: set by the holder of tx_lock, cleared by whoever gives
         *           tx_sem for it
         * \~korean  @brief 쓰는 쪽이 송신 링의 빈자리를 기다린다.
         *           tx_lock을 잡은 쪽이 설정하고 이를 위해 tx_sem을 주는 쪽이 지운다.
         */
#if KW_CFG_SERIAL_RX_RING > 0
    kw_sem_t  rx_sem;               /**<
         * \~english @brief at most 1 token: "look at the port again"
         * \~korean  @brief 토큰은 최대 1개로 포트를 다시 확인하라는 뜻이다.
         */
    kw_ring_t rx_ring;
    uint8_t   rx_buf[KW_CFG_SERIAL_RX_RING];
#endif
#if KW_CFG_SERIAL_TX_RING > 0
    kw_drv_mutex_t tx_lock;         /**<
         * \~english @brief taken by a writer that must wait for the ring, by flush and by configure
         * \~korean  @brief 링을 기다려야 하는 쓰기 작업과 flush, configure가 잡는다.
         */
    kw_sem_t  tx_sem;               /**<
         * \~english @brief at most 1 token, for the holder of tx_lock
         * \~korean  @brief tx_lock을 잡은 쪽을 위한 토큰 최대 1개
         */
    kw_ring_t tx_ring;
    uint8_t   tx_buf[KW_CFG_SERIAL_TX_RING];
#endif
};
#define KW_SERIAL_PF_IRQ    0x01u   /**<
     * \~english @brief the driver has the three interrupt operations
     * \~korean  @brief 드라이버가 세 가지 인터럽트 연산을 지원한다.
     */
#define KW_SERIAL_PF_IN_CB  0x02u   /**<
     * \~english @brief the handler is delivering bytes to the receive callback
     * \~korean  @brief 핸들러가 수신 콜백에 바이트를 전달하고 있다.
     */
#define KW_SERIAL_PF_OLD_CB 0x04u   /**<
     * \~english @brief ...
     *           to one that has been replaced since: somebody waits for the end of this entry
     * \~korean  @brief 바이트를 전달하는 중에 콜백이 교체됐다.
     *           누군가 이번 호출이 끝나기를 기다린다.
     */
#define KW_SERIAL_PF_CONFIG 0x08u   /**<
     * \~english @brief kw_serial_configure() waits for the transmitter: writes of threads wait for it
     * \~korean  @brief kw_serial_configure()가 송신기를 기다리며 스레드의 쓰기는 설정이 끝나기를 기다린다.
     */

/* ---- what a serial driver calls -------------------------------------------------------------------
 * 직렬 드라이버가 호출하는 함수 */
/**
 * \~english @brief In probe(), when the block has its clock: prepares the class part, applies `cfg` with configure() and, with a
 *           receive ring, switches the receive interrupt on (the line of the device is still off).
 *           KW_OK, or the result of configure(). Boot or thread.
 * \~korean  @brief probe()에서 블록에 클록이 들어온 뒤 클래스 부분을 준비하고 configure()로 `cfg`를 적용한다.
 *           수신 링이 있으면 수신 인터럽트를 켠다(장치의 인터럽트 선은 아직 꺼져 있다). KW_OK 또는 configure()의 결과를 반환한다.
 *           부팅 중이나 스레드에서 호출한다.
 */
int  kw_serial_port_init(const struct kw_device *dev, const struct kw_uart_config *cfg);
/**
 * \~english @brief In resume(), when the block has its clock again: applies the settings that were in force and switches the
 *           interrupts on that the port needs.
 *           The rings, their contents and the callback are kept. KW_OK, or the result of configure(). Thread.
 * \~korean  @brief resume()에서 블록의 클록이 돌아오면 이전 설정을 적용하고 포트에 필요한 인터럽트를 켠다.
 *           링과 그 내용, 콜백은 유지한다. KW_OK 또는 configure()의 결과를 반환한다. 스레드에서 호출한다.
 */
int  kw_serial_port_resume(const struct kw_device *dev);
/**
 * \~english @brief The first step of suspend() and remove(): switches both interrupts off and lets every blocked reader and
 *           writer return with KW_ENODEV or with what it has moved.
 *           When it returns, nothing touches the hardware through the class core any more, and no handler of the device is
 *           running: its interrupt lines are off until the driver core switches them on after resume() or probe(), so suspend()
 *           must not refuse behind this call. Thread, or boot in remove(); with a transmit ring it may block for a moment.
 * \~korean  @brief suspend()와 remove()의 첫 단계다.
 *           두 인터럽트를 모두 끄고 대기 중인 모든 읽기·쓰기가 KW_ENODEV 또는 옮긴 바이트 수를 반환하게 한다. 반환하면 클래스
 *           코어를 통한 하드웨어 접근이 없고 장치의 핸들러도 실행 중이지 않다. resume()이나 probe() 뒤에 드라이버 코어가 다시 켤
 *           때까지 장치의 인터럽트 선이 꺼지므로 이 호출 이후 suspend()는 절전을 거부하면 안 된다. 스레드에서 호출하며 remove()는
 *           부팅 중에도 가능하다. 송신 링이 있으면 잠깐 블록할 수 있다.
 */
void kw_serial_port_stop(const struct kw_device *dev);
/**
 * \~english @brief For the interrupt handler while received bytes wait and the receive interrupt is on: takes up to
 *           KW_SERIAL_BURST bytes out of the hardware and hands them to the callback or puts them into the ring.
 *           Bytes that are left bring the interrupt again. Interrupt, no lock held.
 * \~korean  @brief 수신 인터럽트가 켜져 있고 받은 바이트가 대기 중일 때 인터럽트 핸들러가 호출한다.
 *           하드웨어에서 최대 KW_SERIAL_BURST바이트를 꺼내 콜백에 전달하거나 링에 넣는다. 바이트가 남으면 인터럽트가 다시
 *           발생한다. 인터럽트 문맥에서 락 없이 호출한다.
 */
void kw_serial_rx_service(const struct kw_device *dev);
/**
 * \~english @brief For the interrupt handler while the transmit FIFO has room and the transmit interrupt is on: moves up to
 *           KW_SERIAL_BURST bytes from the ring to the hardware; switches the interrupt off when the ring is empty.
 *           Interrupt, no lock held.
 * \~korean  @brief 송신 인터럽트가 켜져 있고 송신 FIFO에 자리가 있을 때 인터럽트 핸들러가 호출한다.
 *           링에서 하드웨어로 최대 KW_SERIAL_BURST바이트를 옮기고 링이 비면 인터럽트를 끈다. 인터럽트 문맥에서 락 없이 호출한다.
 */
void kw_serial_tx_service(const struct kw_device *dev);
/**
 * \~english @brief For tx_irq(dev, 1) of a driver whose hardware reports that a place in the transmit FIFO has BECOME free, and
 *           not that one is free: moves bytes from the ring to the hardware at once, so that there will be such an event.
 *           Nothing without a ring. Any context, port lock held.
 * \~korean  @brief 송신 FIFO에 빈자리가 생기는 순간만 알리는 하드웨어의 tx_irq(dev, 1)에서 사용한다.
 *           그런 이벤트가 발생하도록 링의 바이트를 하드웨어로 즉시 옮긴다. 링이 없으면 아무것도 하지 않는다. 어느 문맥에서나 포트
 *           락을 잡고 호출한다.
 */
void kw_serial_tx_start(const struct kw_device *dev);
/**
 * \~english @brief For rx_irq(dev, 1) of a driver whose hardware reports that a byte HAS ARRIVED, and not that one waits: with a
 *           byte waiting already, asks for one run of the interrupt handler, which has to look at the state of the
 *           receiver and not only at the requests.
 *           While the lines of the device are off it comes when they go on. Without effect on RISC-V (kw_arch_irq_pend() in
 *           kw/drv_arch.h). Any context, port lock held.
 * \~korean  @brief 바이트가 도착하는 순간만 알리는 하드웨어의 rx_irq(dev, 1)에서 사용한다.
 *           이미 기다리는 바이트가 있으면 인터럽트 핸들러를 한 번 실행하도록 요청한다. 핸들러는 요청뿐 아니라 수신기의 상태도
 *           확인해야 한다. 장치의 선이 꺼져 있으면 켜질 때 실행된다. RISC-V에서는 효과가 없다(kw/drv_arch.h의
 *           kw_arch_irq_pend()). 어느 문맥에서나 포트 락을 잡고 호출한다.
 */
void kw_serial_rx_start(const struct kw_device *dev);

/* ---- consumer calls -------------------------------------------------------------------------------
 * 사용자가 호출하는 함수 */
/**
 * \~english @brief Reads 1 to `len` bytes: returns as soon as at least one byte is there, with as many as are there.
 *           timeout: ticks, KW_NO_WAIT or KW_FOREVER. The ring holds what arrived since the probe or since the last read: who
 *           wants new bytes only reads with KW_NO_WAIT until KW_EAGAIN first. Without a ring the call looks into the hardware
 *           FIFO once per tick. Bytes with a framing or parity error and breaks are counted and not delivered. Returns the count
 *           (>= 1); KW_EAGAIN: nothing there, with KW_NO_WAIT; KW_ETIMEOUT; KW_ENODEV: the port is not ready, or was stopped
 *           while the call waited; KW_EISR: it would have to wait where that is not allowed; KW_EINVAL: `len` is 0, or a receive
 *           callback is installed, also while the call waits. Thread; boot and interrupt with KW_NO_WAIT.
 * \~korean  @brief 1~`len`바이트를 읽는다.
 *           한 바이트라도 도착하면 그때 읽을 수 있는 만큼 읽고 바로 반환한다. timeout은 틱 수, KW_NO_WAIT 또는 KW_FOREVER다.
 *           링에는 probe나 마지막 읽기 이후 도착한 바이트가 남아 있다. 새 바이트만 필요하면 먼저 KW_NO_WAIT로 KW_EAGAIN이 나올
 *           때까지 읽어 둔다. 링이 없으면 틱마다 하드웨어 FIFO를 한 번 확인한다. 프레이밍·패리티 오류가 있는 바이트와 브레이크는
 *           횟수만 세고 전달하지 않는다. 읽은 수(>= 1)를 반환한다. KW_NO_WAIT로 읽을 것이 없으면 KW_EAGAIN, 시간이 지나면
 *           KW_ETIMEOUT, 포트가 준비되지 않았거나 대기 중 멈추면 KW_ENODEV, 대기할 수 없는 문맥에서 기다려야 하면 KW_EISR다.
 *           `len`이 0이거나 수신 콜백이 설치된 경우(대기 중에 설치된 경우도 포함) KW_EINVAL이다. 스레드에서 호출한다. 부팅 중이나
 *           인터럽트에서는 KW_NO_WAIT로만 호출한다.
 */
int  kw_serial_read(const struct kw_device *dev, void *buf, uint32_t len, uint32_t timeout);
/**
 * \~english @brief Writes `len` bytes (0: returns 0).
 *           A write of at most KW_SERIAL_BURST bytes that fits is one piece; longer writes of two threads may mix at borders of
 *           16 bytes: threads whose longer messages must stay whole take a mutex of their own around the call. With a transmit
 *           ring a thread blocks while the ring is full; without one, or in a caller that cannot wait (interrupt, boot,
 *           interrupts masked), the call spins: it moves the ring into the hardware first, then its own bytes, so nothing is lost
 *           and the order holds. A thread also waits, at most 120 ms, while kw_serial_configure() changes the settings. Returns
 *           the number of bytes sent or queued: `len`, or fewer when the port was stopped meanwhile or the transmitter took
 *           nothing for 20 ms; KW_ENODEV: not ready; KW_ETIMEOUT: not one byte could be sent; KW_EINVAL: `len` above 0x7FFFFFFF.
 *           Any context except a fault handler.
 * \~korean  @brief `len`바이트를 쓴다(0이면 0 반환).
 *           공간에 들어가는 KW_SERIAL_BURST바이트 이하의 쓰기는 한 번에 처리한다. 더 긴 두 스레드의 쓰기는 16바이트 경계에서 섞일
 *           수 있으므로 메시지를 온전히 유지하려면 자체 mutex를 잡고 호출한다. 송신 링이 있으면 꽉 찬 동안 스레드가 블록한다.
 *           링이 없거나 대기할 수 없는 문맥(인터럽트, 부팅 중, 인터럽트 마스킹)에서는 반복 확인한다. 먼저 링을 하드웨어로 비운 뒤
 *           자기 바이트를 보내므로 손실 없이 순서를 지킨다. kw_serial_configure()가 설정을 바꾸는 동안에도 스레드는 최대 120 ms
 *           기다린다. 보냈거나 큐에 넣은 바이트 수를 반환한다. 보통 `len`이며 도중에 포트가 멈췄거나 송신기가 20 ms 동안 아무것도
 *           받지 않았다면 더 적을 수 있다. 준비되지 않았으면 KW_ENODEV, 한 바이트도 못 보냈으면 KW_ETIMEOUT, `len`이 0x7FFFFFFF를
 *           넘으면 KW_EINVAL이다. 폴트 핸들러 외의 모든 문맥에서 호출한다.
 */
int  kw_serial_write(const struct kw_device *dev, const void *buf, uint32_t len);
/**
 * \~english @brief kw_serial_write() for a line that must stay whole: calls of THIS function by threads never mix with each
 *           other, on any port.
 *           Bytes of a plain kw_serial_write(), of a handler and of the fault output may still fall in between. A caller that
 *           cannot block gets a plain kw_serial_write(). Parameters, results and contexts of that call. Not for modules.
 * \~korean  @brief 줄 전체를 붙여 쓰기 위한 kw_serial_write()다.
 *           어느 포트에서든 스레드들이 이 함수를 호출하면 서로 섞이지 않는다. 일반 kw_serial_write(), 핸들러, 폴트 출력의
 *           바이트는 중간에 들어올 수 있다. 블록할 수 없는 호출자는 일반 kw_serial_write()로 처리한다. 인자, 결과, 호출 문맥도 그
 *           함수와 같다. 모듈에서는 쓰지 않는다.
 */
int  kw_serial_write_atomic(const struct kw_device *dev, const void *buf, uint32_t len);
/**
 * \~english @brief kw_serial_write() of text: every '\n' leaves as CR LF.
 *           Returns `len` when all of it is sent or queued, or the first negative result of kw_serial_write(); a part of the text
 *           may be out then. Blocking, contexts and mixing are those of kw_serial_write(); no line lock is taken. Formatted text:
 *           kw_serial_printf() in kw/fmt.h.
 * \~korean  @brief 텍스트용 kw_serial_write()다.
 *           모든 '\n'을 CR LF로 내보낸다. 전부 보내거나 큐에 넣으면 `len`, 아니면 kw_serial_write()가 처음 반환한 음숫값을
 *           돌려준다. 이때 텍스트 일부는 이미 나갔을 수 있다. 블록 여부, 호출 문맥, 출력이 섞이는 조건은 kw_serial_write()와 같고
 *           줄 락은 잡지 않는다. 서식 있는 텍스트는 kw/fmt.h의 kw_serial_printf()를 쓴다.
 */
int  kw_serial_write_text(const struct kw_device *dev, const char *buf, uint32_t len);
#ifndef KW_MODULE_BUILD
/**
 * \~english @brief The mutex of kw_serial_write_atomic(), for a function of the firmware that writes one line in several pieces.
 *           lock: 1, it is held; 0: the caller cannot block (handler, boot, interrupts masked) and writes without it. unlock:
 *           `held` is that result. In between only writes to serial devices: every thread that prints waits.
 * \~korean  @brief 펌웨어 함수가 한 줄을 여러 조각으로 쓸 때 이용하는 kw_serial_write_atomic()의 mutex다.
 *           lock이 1을 반환하면 락을 잡았다. 0이면 호출자가 블록할 수 없어(핸들러, 부팅 중, 인터럽트 마스킹) 락 없이 쓴다.
 *           unlock의 `held`에는 그 결과를 준다. 출력하는 모든 스레드가 기다리므로 두 호출 사이에는 직렬 장치에 쓰기만 한다.
 */
int  kw_serial_line_lock(void);
void kw_serial_line_unlock(int held);
#endif
/**
 * \~english @brief The device of /chosen/stdout-path, or NULL: the board has none.
 *           The way of a module to the console, which has no KW_DT_CONSOLE; the same source built into the firmware may use it,
 *           too. Any context.
 * \~korean  @brief /chosen/stdout-path의 장치.
 *           보드에 없으면 NULL이다. KW_DT_CONSOLE이 없는 모듈이 콘솔을 쓰는 방법이다. 같은 소스를 펌웨어에 넣어 빌드해도 쓸 수
 *           있다. 어느 문맥에서나 호출한다.
 */
const struct kw_device *kw_console_dev(void);
/**
 * \~english @brief Sends `len` bytes past the transmit ring and never blocks: spins while the FIFO is full, at most 20 ms without
 *           progress.
 *           The bytes may fall between those of a thread that writes with kw_serial_write(). Returns the number of bytes sent, 0
 *           to `len`; 0 on a port that is not ready. Any context except a fault handler.
 * \~korean  @brief 송신 링을 거치지 않고 `len`바이트를 보낸다.
 *           블록하지 않으며 FIFO가 꽉 차면 진행이 없는 동안 최대 20 ms 반복 확인한다. kw_serial_write()로 쓰는 스레드의 바이트
 *           사이에 끼어들 수 있다. 보낸 바이트 수(0~`len`)를 반환한다. 포트가 준비되지 않았으면 0이다. 폴트 핸들러 외의 모든
 *           문맥에서 호출한다.
 */
uint32_t kw_serial_write_polled(const struct kw_device *dev, const void *buf, uint32_t len);
/**
 * \~english @brief Waits until everything written has left the shift register, at most `timeout_ms` milliseconds (up to 60000).
 *           KW_OK; KW_ETIMEOUT; KW_ENODEV; KW_EINVAL: timeout_ms; KW_ENOTSUP: hardware without interrupts cannot tell; KW_EISR.
 *           Thread.
 * \~korean  @brief 기록한 데이터가 시프트 레지스터를 모두 빠져나갈 때까지 최대 `timeout_ms`밀리초(최대 60000) 기다린다.
 *           KW_OK, KW_ETIMEOUT, KW_ENODEV, KW_EINVAL(timeout_ms 오류), KW_ENOTSUP(인터럽트 없는 하드웨어는 확인 불가), KW_EISR 중
 *           하나를 반환한다. 스레드에서 호출한다.
 */
int  kw_serial_flush(const struct kw_device *dev, uint32_t timeout_ms);
/**
 * \~english @brief Changes the line settings; waits first, at most 100 ms, until everything written has left the shift register.
 *           What another thread writes meanwhile with kw_serial_write() waits for the new settings; without a transmit ring only
 *           once the FIFO is full, and what still found room in it leaves with the old ones. Lost are: received bytes that still
 *           stand in the hardware FIFO; what the transmit FIFO holds if flow control, a very low baud rate or polled output and
 *           handlers without a pause keep it busy for the whole 100 ms. KW_OK; KW_ENOTSUP and KW_EINVAL as configure() of the
 *           driver, the old settings are kept; KW_ENODEV; KW_EISR. Thread.
 * \~korean  @brief 회선 설정을 바꾼다.
 *           먼저 기록한 데이터가 시프트 레지스터를 모두 빠져나갈 때까지 최대 100 ms 기다린다. 그동안 다른 스레드의
 *           kw_serial_write()는 새 설정을 기다린다. 송신 링이 없으면 FIFO가 찬 뒤에만 기다리며 그전에 들어간 데이터는 이전
 *           설정으로 나간다. 하드웨어 FIFO에 남은 수신 바이트는 잃는다. 흐름 제어, 매우 낮은 전송 속도, 쉼 없는 폴링 출력과
 *           핸들러 때문에 100 ms 내내 바쁘면 송신 FIFO의 내용도 잃는다. 성공은 KW_OK다. KW_ENOTSUP과 KW_EINVAL은 드라이버의
 *           configure()와 같으며 이전 설정을 유지한다. KW_ENODEV, KW_EISR도 가능하다. 스레드에서 호출한다.
 */
int  kw_serial_configure(const struct kw_device *dev, const struct kw_uart_config *cfg);
/**
 * \~english @brief Copies the settings in force.
 *           KW_OK or KW_ENODEV. Any context.
 * \~korean  @brief 현재 적용된 설정을 복사한다.
 *           KW_OK 또는 KW_ENODEV를 반환한다. 어느 문맥에서나 호출한다.
 */
int  kw_serial_get_config(const struct kw_device *dev, struct kw_uart_config *cfg);
/**
 * \~english @brief Copies the error counters.
 *           KW_OK or KW_ENODEV. Any context.
 * \~korean  @brief 오류 카운터를 복사한다.
 *           KW_OK 또는 KW_ENODEV를 반환한다. 어느 문맥에서나 호출한다.
 */
int  kw_serial_get_stats(const struct kw_device *dev, struct kw_uart_stats *st);
/**
 * \~english @brief Installs (cb != NULL), replaces or removes (cb == NULL) the receive callback; `arg` is handed to it.
 *           While one is installed every received byte goes to it and kw_serial_read() returns KW_EINVAL. When the call returns,
 *           the previous callback is not running and will not be called again, and none is ever called with the argument of
 *           another one. KW_OK; KW_ENOTSUP: the driver has no interrupt operations; KW_ENODEV: the port is not ready, and nothing
 *           has changed: a callback that was installed before a suspend stays, may still be running while the suspend is under
 *           way, and is called again after the resume. Thread or boot, never the callback itself.
 * \~korean  @brief 수신 콜백을 설치(cb != NULL), 교체하거나 제거(cb == NULL)한다.
 *           `arg`를 콜백에 넘긴다. 콜백이 있으면 수신한 모든 바이트를 그곳에 전달하며 kw_serial_read()는 KW_EINVAL을 반환한다.
 *           반환 시 이전 콜백은 실행 중이지 않고 다시 호출되지 않는다. 다른 콜백의 인자로 호출되는 일도 없다. 성공은 KW_OK,
 *           드라이버가 인터럽트 연산을 지원하지 않으면 KW_ENOTSUP이다. 포트가 준비되지 않았으면 KW_ENODEV이며 아무것도 바뀌지
 *           않는다. 절전 전 설치한 콜백은 유지되며 절전 진입 중에도 실행 중일 수 있고 복귀 후 다시 호출된다. 스레드나 부팅 중에
 *           호출하며 콜백 자체에서는 절대 호출하지 않는다.
 */
int  kw_serial_set_rx_callback(const struct kw_device *dev, kw_serial_rx_cb_t cb, void *arg);
/**
 * \~english @brief Returns the number of bytes waiting in the receive ring; 0 without a ring.
 *           Any context.
 * \~korean  @brief 수신 링에 대기 중인 바이트 수를 반환한다.
 *           링이 없으면 0이다. 어느 문맥에서나 호출한다.
 */
uint32_t kw_serial_rx_avail(const struct kw_device *dev);

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/**
 * \~english @brief For the unload of a module, behind kw_dev_cb_purge(): removes every receive callback whose function or
 *           argument lies in [lo, hi), on suspended ports and on ports that are being suspended, too.
 *           When it returns none of them is running. Returns their number. Thread.
 * \~korean  @brief 모듈을 내릴 때 kw_dev_cb_purge() 뒤에서 함수나 인자가 [lo, hi)에 있는 모든 수신 콜백을 제거한다.
 *           절전 중이거나 진입 중인 포트도 포함한다. 반환하면 해당 콜백은 모두 실행을 마친 상태다. 제거한 수를 반환한다.
 *           스레드에서 호출한다.
 */
uint32_t kw_serial_purge(uintptr_t lo, uintptr_t hi);
#endif

#if KW_CFG_DRIVER_MODULES
/**
 * \~english @brief What a loadable serial driver calls instead of kw_driver_register(), whose contract it has.
 *           Thread.
 * \~korean  @brief 적재형 직렬 드라이버가 kw_driver_register() 대신 같은 규약으로 호출한다.
 *           스레드에서 호출한다.
 */
int kw_serial_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#endif /* KW_CFG_DRIVER_MODEL / KW_CFG_DRIVER_MODEL 설정 */
#endif /* KW_DRIVERS_SERIAL_H / KW_DRIVERS_SERIAL_H 헤더 가드 */
