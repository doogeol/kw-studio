/**
 * @file
 * \~english @brief One data phase of an SPI controller by DMA: what the drivers of controllers with a data FIFO and DMA request
 *           lines have in common.
 *           For controller drivers of class "spi" in the firmware; it is not exported to loadable modules.
 *
 *           A phase is moved in pieces, all in one chip-select cycle. The driver writes its registers around two calls:
 *
 *               struct kw_spi_dma_job j = { .tx = .., .rx = .., .len = .., .reg = <bus address of the data register>, .sides = ..
 *               };
 *               while ((n = kw_spi_dma_begin(&d->dma, &j)) != 0u) {
 *                   <thresholds = d->dma.burst, request lines on>              AFTER the start of the channels
 *                   r = kw_drv_wait(&d->dma.wait, d->dma.dma, kw_dma_poll, <limit for n bytes>);
 *                   <request lines off>                                        BEFORE their stop
 *                   r = kw_spi_dma_end(&d->dma, &j, r);
 *                   if (r != KW_OK) <end the cycle, return r>;
 *               }
 *               <move the j.len bytes from j.tx to j.rx that are left with the CPU>
 *
 *           The outcome of a piece comes from one place: what kw_dma_stop() says about the channels. After an error DMA is given
 *           up: the channels go back to their controller, d->dma.dma is NULL, and every later kw_spi_dma_begin() answers 0 until
 *           the next probe, so that the CPU moves the data. A driver uses d->dma.dma only between a kw_spi_dma_begin() that
 *           returned a piece and its kw_spi_dma_end().
 * \~korean  @brief SPI 컨트롤러의 데이터 단계 하나를 DMA로 처리한다.
 *           데이터 FIFO와 DMA 요청선이 있는 컨트롤러 드라이버의 공통 기능이다. 펌웨어의 "spi" 클래스 컨트롤러 드라이버용이며
 *           적재형 모듈에는 내보내지 않는다. 한 단계를 여러 조각으로 나눠도 모두 한 번의 칩 선택 주기 안에 옮긴다. 드라이버는 두
 *           호출 전후에 레지스터를 쓴다. struct kw_spi_dma_job j = { .tx = .., .rx = .., .len = .., .reg = <데이터 레지스터의
 *           버스 주소>, .sides = .. }; while ((n = kw_spi_dma_begin(&d->dma, &j)) != 0u) { <임계값 = d->dma.burst, 요청선 켜기>
 *           채널을 시작한 다음에 한다. r = kw_drv_wait(&d->dma.wait, d->dma.dma, kw_dma_poll, <n바이트 제한 시간>); <요청선 끄기>
 *           채널을 멈추기 전에 한다. r = kw_spi_dma_end(&d->dma, &j, r); if (r != KW_OK) <주기를 끝내고 r 반환>; } <남은
 *           j.len바이트를 CPU로 j.tx에서 j.rx로 옮긴다> 각 조각의 처리 결과는 kw_dma_stop()이 채널에 대해 알려 주는 값으로만
 *           판단한다. 오류가 나면 DMA 사용을 포기한다. 채널을 컨트롤러에 반납하고 d->dma.dma가 NULL이 된다. 그 뒤 다음 probe까지
 *           kw_spi_dma_begin()은 항상 0을 반환해 CPU가 데이터를 옮긴다. 드라이버는 kw_spi_dma_begin()이 조각을 반환한 뒤 해당
 *           kw_spi_dma_end()를 호출할 때까지만 d->dma.dma를 쓴다.
 */
#ifndef KW_DRIVERS_SPI_DMA_H
#define KW_DRIVERS_SPI_DMA_H

#include <kw/dma_map.h>
#include <kw/drivers/dma.h>
#include <kw/drv_os.h>

/**
 * \~english @brief Bits of kw_spi_dma_job.sides.
 * \~korean  @brief kw_spi_dma_job.sides의 비트
 */
#define KW_SPI_DMA_RX   1u          /**<
     * \~english @brief the receive channel runs
     * \~korean  @brief 수신 채널 실행
     */
#define KW_SPI_DMA_TX   2u          /**<
     * \~english @brief the transmit channel runs
     * \~korean  @brief 송신 채널 실행
     */
#define KW_SPI_DMA_MAX  4095u       /**<
     * \~english @brief most bytes of a piece: what every DMA controller takes in one block, without a list
     * \~korean  @brief 한 조각의 최대 바이트 수.
     *           모든 DMA 컨트롤러가 목록 없이 한 블록으로 처리할 수 있는 크기다.
     */

/**
 * \~english @brief State of the DMA of one SPI controller: a member of the data of its device.
 *           Guarded by the lock of the bus, but for what the comments say.
 * \~korean  @brief SPI 컨트롤러 하나의 DMA 상태.
 *           장치 데이터의 멤버이며 별도 설명이 없으면 버스 락으로 보호한다.
 */
struct kw_spi_dma {
    const struct kw_device *dma;        /**<
         * \~english @brief the DMA controller; NULL: none, or given up
         * \~korean  @brief DMA 컨트롤러.
         *           NULL이면 없거나 사용을 포기했다.
         */
    struct kw_drv_wait wait;            /**<
         * \~english @brief for kw_drv_wait().
         *           A handler of the driver wakes it when its controller has an error
         * \~korean  @brief kw_drv_wait()용.
         *           컨트롤러에 오류가 나면 드라이버의 핸들러가 깨운다.
         */
    uint32_t min;                       /**<
         * \~english @brief shortest phase for DMA, bytes; UINT32_MAX: no DMA (none, or given up)
         * \~korean  @brief DMA를 쓸 최소 단계 길이(바이트).
         *           UINT32_MAX이면 DMA를 쓰지 않는다(없거나 포기함).
         */
    uint8_t  chan[2];                   /**<
         * \~english @brief [0] receive, [1] transmit; equal: one channel serves both directions in turn
         * \~korean  @brief [0]은 수신, [1]은 송신이다.
         *           같으면 한 채널로 두 방향을 번갈아 처리한다.
         */
    uint8_t  burst;                     /**<
         * \~english @brief bytes per request: the threshold that the driver programs for both FIFOs
         * \~korean  @brief 요청당 바이트 수.
         *           드라이버가 두 FIFO에 설정할 임계값이다.
         */
    uint8_t  pending;                   /**<
         * \~english @brief channels that have not completed; guarded by the lock of the DMA controller
         * \~korean  @brief 완료하지 않은 채널.
         *           DMA 컨트롤러의 락으로 보호한다.
         */
    KW_DMA_BUF(scratch, 1u);            /**<
         * \~english @brief the byte that is sent when there is no data, or that takes what nobody wants
         * \~korean  @brief 데이터가 없을 때 보내거나 필요 없는 데이터를 받아 두는 바이트
         */
};

/**
 * \~english @brief One data phase, on the stack of the driver.
 *           The driver fills in the first five members; the rest belongs to the calls.
 * \~korean  @brief 드라이버 스택의 데이터 단계 한 건.
 *           드라이버가 앞의 다섯 멤버를 채우고 나머지는 호출한 함수가 관리한다.
 */
struct kw_spi_dma_job {
    const uint8_t *tx;                  /**<
         * \~english @brief bytes to send; NULL with KW_SPI_DMA_TX: FFh is sent
         * \~korean  @brief 보낼 바이트.
         *           KW_SPI_DMA_TX가 있고 NULL이면 FFh를 보낸다.
         */
    uint8_t *rx;                        /**<
         * \~english @brief where received bytes go; NULL with KW_SPI_DMA_RX: they are dropped
         * \~korean  @brief 수신 바이트를 넣을 곳.
         *           KW_SPI_DMA_RX가 있고 NULL이면 버린다.
         */
    uint32_t len;                       /**<
         * \~english @brief bytes still to move.
         *           kw_spi_dma_end() advances tx and rx and reduces len
         * \~korean  @brief 남은 바이트 수.
         *           kw_spi_dma_end()가 tx와 rx를 앞으로 옮기고 len을 줄인다.
         */
    uint32_t reg;                       /**<
         * \~english @brief bus address of the data register, which takes accesses of one byte
         * \~korean  @brief 한 바이트씩 접근할 수 있는 데이터 레지스터의 버스 주소
         */
    uint32_t sides;                     /**<
         * \~english @brief KW_SPI_DMA_RX | KW_SPI_DMA_TX
         * \~korean  @brief KW_SPI_DMA_RX | KW_SPI_DMA_TX 조합
         */
    uint32_t n;                         /**<
         * \~english @brief bytes of the running piece
         * \~korean  @brief 현재 조각의 바이트 수
         */
    uint32_t bus[2];                    /**<
         * \~english @brief mapped addresses of the running piece: [0] receive, [1] transmit
         * \~korean  @brief 현재 조각의 매핑된 주소.
         *           [0]은 수신, [1]은 송신
         */
};

/**
 * \~english @brief Claims the channels.
 *           For probe(), with the data of the device zeroed and the controller switched on.
 *             dma    the DMA controller of the node, or NULL: KW_OK, and the driver works without DMA
 *             rx     channel | request << 8 of the receive direction: cells 0 and 1 of its dmas entry
 *             tx     the same for the transmit direction; equal to rx: one channel for both
 *             depth  bytes in each FIFO, at least 4. s->burst becomes the largest burst of the DMA controller up to half of it
 *           min    shortest phase in bytes for which DMA pays, at least 16: headers then never use it Returns KW_OK, or the
 *                  result of kw_dma_request(): KW_EBUSY, KW_EINVAL, KW_ENODEV; then nothing is claimed and the probe of the
 *                  driver fails with it. Thread or boot.
 * \~korean  @brief 채널을 확보한다.
 *           probe()에서 장치 데이터를 0으로 지우고 컨트롤러를 켠 상태로 호출한다. dma는 노드의 DMA 컨트롤러다. NULL이면 KW_OK를
 *           반환하고 DMA 없이 동작한다. rx는 수신 방향의 channel | request << 8로, 해당 dmas 항목의 셀 0과 1이다. tx는 송신
 *           방향의 같은 값이며 rx와 같으면 한 채널을 양방향으로 쓴다. depth는 각 FIFO의 바이트 수로 최소 4다. s->burst에는 그
 *           절반 이하인 DMA 컨트롤러의 최대 버스트 크기가 들어간다. min은 DMA가 유리해지는 최소 단계 길이(바이트)로 적어도
 *           16이므로 헤더는 항상 DMA를 쓰지 않는다. KW_OK 또는 kw_dma_request()의 오류(KW_EBUSY, KW_EINVAL, KW_ENODEV)를
 *           반환한다. 오류면 확보된 채널이 없고 드라이버의 probe도 같은 오류로 실패한다. 스레드나 부팅 중에 호출한다.
 */
int kw_spi_dma_init(struct kw_spi_dma *s, const struct kw_device *dma, uint32_t rx, uint32_t tx, uint32_t depth, uint32_t min);

/**
 * \~english @brief Releases the channels, unless that is done: DMA is given up.
 *           Always completes. A channel whose stop the hardware does not confirm is lost (kw_dma_release()): no callback of it
 *           reaches s, and a new kw_spi_dma_init() answers KW_EBUSY until it has stopped. For remove(), when no transfer runs or
 *           can start. Thread or boot.
 * \~korean  @brief 아직 반납하지 않은 채널을 반납하고 DMA 사용을 포기한다.
 *           항상 완료한다. 하드웨어가 정지를 확인하지 않은 채널은 잃어버린 상태가 된다(kw_dma_release()). 해당 콜백은 s에
 *           도달하지 않으며 정지할 때까지 새 kw_spi_dma_init() 호출은 KW_EBUSY를 반환한다. remove()에서 진행 중인 전송이 없고
 *           새로 시작할 수도 없을 때 호출한다. 스레드나 부팅 중에 쓴다.
 */
void kw_spi_dma_exit(struct kw_spi_dma *s);

/**
 * \~english @brief Starts the next piece of j: maps the buffers, then starts the receive and the transmit channel.
 *           Returns the bytes of the piece: at most KW_SPI_DMA_MAX, a multiple of the burst and of KW_DMA_ALIGN. The driver
 *           switches its request lines on now and calls kw_drv_wait(). Returns 0: the CPU has to move all that is left. DMA is
 *           not used, because there is none or it was given up, j->len is below the minimum, tx or rx is not aligned to
 *           KW_DMA_ALIGN, the caller cannot block, or tx and rx are the same buffer (or both NULL) and both sides run; or a
 *           buffer cannot be mapped; or the controller refused a start, which gives DMA up. Nothing is mapped then, and no
 *           channel gets a request. Thread or boot, the bus locked, the request lines off, no spinlock held.
 * \~korean  @brief j의 다음 조각을 시작한다.
 *           버퍼를 매핑한 다음 수신과 송신 채널을 시작한다. 반환하는 조각의 바이트 수는 최대 KW_SPI_DMA_MAX이며 버스트 크기와
 *           KW_DMA_ALIGN의 공배수다. 드라이버는 이때 요청선을 켜고 kw_drv_wait()를 호출한다. 0을 반환하면 남은 부분을 모두 CPU로
 *           옮겨야 한다. 다음 경우에는 DMA를 쓰지 않는다. DMA가 없거나 사용을 포기했거나, j->len이 최솟값보다 작거나, tx 또는
 *           rx가 KW_DMA_ALIGN에 맞춰 정렬되지 않았거나, 호출자가 블록할 수 없거나, 양쪽을 다 쓰는데 tx와 rx가 같은 버퍼이거나 둘
 *           다 NULL인 경우다. 버퍼를 매핑하지 못하거나 컨트롤러가 시작을 거부해 DMA를 포기한 경우도 같다. 이때 매핑은 남지 않고
 *           어느 채널에도 요청이 가지 않는다. 스레드나 부팅 중에 버스 락을 잡고 요청선을 끈 상태로 스핀락 없이 호출한다.
 */
uint32_t kw_spi_dma_begin(struct kw_spi_dma *s, struct kw_spi_dma_job *j);

/**
 * \~english @brief Ends the piece that kw_spi_dma_begin() started, behind the wait and with the request lines OFF: stops
 *           transmit, then receive, and unmaps the buffers.
 *           r: the result of kw_drv_wait(). Both request enables are off before this call, and the request lines of the
 *           controller are low while they are off. That is what keeps a channel that does not confirm its stop from the buffer,
 *           which is the caller's again. A controller whose lines can rise without the enable must not use this helper.
 *             KW_OK        every byte of the piece was moved, also when r is a time-out that the end just outran; j is advanced
 *             KW_ETIMEOUT  bytes are left (any other r is returned the same way)
 *           KW_EIO       a channel had a bus error; or bytes are left although the wait was ended (the handler of the driver saw
 *                        an error); or a channel did not confirm its stop; the buffers are unmapped all the same After an error
 *                        DMA is given up, and what a receive buffer holds is undefined. Thread or boot, no spinlock held.
 * \~korean  @brief 기다린 뒤 요청선을 끄고 kw_spi_dma_begin()이 시작한 조각을 끝낸다.
 *           송신, 수신 순으로 정지하고 버퍼 매핑을 해제한다. r은 kw_drv_wait()의 결과다. 호출 전에 두 요청의 활성화 비트를 모두
 *           끄고 꺼진 동안에는 컨트롤러의 요청선이 low여야 한다. 그래야 정지를 확인하지 않은 채널이 호출자에게 돌아간 버퍼에
 *           접근하지 못한다. 비트를 켜지 않아도 선이 올라갈 수 있는 컨트롤러는 이 함수를 쓰면 안 된다. 전부 옮겼으면 KW_OK이며
 *           j를 전진시킨다. r이 시간 초과여도 그 직전에 전송이 끝났다면 같다. 바이트가 남아 있으면 KW_ETIMEOUT이며 다른 r도
 *           그대로 반환한다. 채널에 버스 오류가 있거나, 대기가 끝났는데도 바이트가 남았거나(드라이버 핸들러가 오류 감지), 채널이
 *           정지를 확인하지 않으면 KW_EIO다. 이때도 버퍼 매핑은 해제한다. 오류 뒤에는 DMA를 포기하며 수신 버퍼의 내용은 정의되지
 *           않는다. 스레드나 부팅 중에 스핀락 없이 호출한다.
 */
int kw_spi_dma_end(struct kw_spi_dma *s, struct kw_spi_dma_job *j, int r);

#endif /* KW_DRIVERS_SPI_DMA_H / KW_DRIVERS_SPI_DMA_H 헤더 가드 */
