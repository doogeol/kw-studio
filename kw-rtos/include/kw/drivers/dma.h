/**
 * @file
 * \~english @brief DMA engine class (class "dma").
 *
 *           A DMA controller moves data from memory to memory, or between memory and the data register of a peripheral, without
 *           the CPU. It has channels. A consumer (a peripheral driver) claims one channel with kw_dma_request() and then runs one
 *           transfer at a time on it:
 *
 *               kw_dma_map(buf, len, KW_DMA_FROM_DEVICE, &bus);              (kw/dma_map.h)
 *               x.src = (uint32_t)cfg->res.base + UART_DATA;  x.dst = bus;  x.len = len;
 *               x.dir = KW_DMA_DEV_TO_MEM;  x.width = 1;  x.burst = 1;  x.flags = 0;
 *               kw_dma_start(cfg->dma, cfg->dma_chan, &x);
 *               <switch the DMA request of the peripheral on>
 *               ... done(arg, status) is called by the controller's interrupt handler: it wakes the thread ...
 *               <switch the DMA request of the peripheral off>
 *               r = kw_dma_stop(cfg->dma, cfg->dma_chan, &left);     how it ended (and its end, if it still ran)
 *               kw_dma_unmap(buf, len, KW_DMA_FROM_DEVICE, bus);
 *               if (r == KW_ETIMEOUT)                                 the hardware did not confirm the stop: no DMA any more,
 *                   kw_dma_release(cfg->dma, cfg->dma_chan);          the request stays off, the channel goes back
 *
 *           Controller, channel and request line are devicetree data of the consumer's node:
 *
 *               dmas = <&dma0 CHANNEL REQUEST>;      ->  cfg->dma, cfg->dma_chan, cfg->dma_req
 *
 *           Addresses are 32-bit BUS addresses. A buffer is mapped by its owner before the start and unmapped after the transfer
 *           has ended: when kw_dma_start() has returned an error, or kw_dma_stop() anything but KW_ETIMEOUT. Behind KW_ETIMEOUT
 *           only the buffer of a peripheral transfer goes back, under the condition given at kw_dma_stop(). The data register of
 *           a peripheral is named by its register address and is never mapped.
 *
 *           Locking. Every controller has one spinlock. Each function below takes it, and the completion callback is called with
 *           it held. Three rules follow:
 *             1. a callback is short, never blocks and calls no kw_dma_*() function of that controller
 *                (it records the status and wakes a thread: kw_drv_wake(), kw_sem_give());
 *             2. a consumer calls no kw_dma_*() function while it holds a spinlock that its callback takes
 *                (order: controller lock first, consumer lock second);
 *             3. when kw_dma_stop() or kw_dma_release() has returned, the callback of that channel is not
 *                running and will not be called for the transfer that was stopped. That also holds for a
 *                transfer which had finished in the hardware while its callback had not been called yet:
 *                the stop consumes that completion and reports it by left = 0.
 *
 *           Waiting. No function here blocks. kw_dma_start(), kw_dma_stop() and the interrupt handler busy-wait, with the lock
 *           held and interrupts masked, only while the hardware has not confirmed a stop or taken a command: at most
 *           KW_CFG_DMA_TIMEOUT_US per call (the handler: per channel that needs it). Hardware that works answers within a few bus
 *           cycles.
 * \~korean  @brief DMA 엔진 클래스("dma").
 *           DMA 컨트롤러는 CPU를 거치지 않고 메모리끼리 또는 메모리와 주변 장치의 데이터 레지스터 사이에서 데이터를 옮긴다.
 *           컨트롤러에는 채널이 있다. 사용자(주변 장치 드라이버)는 kw_dma_request()로 채널 하나를 확보한 뒤 한 번에 한 건씩
 *           전송한다. kw_dma_map(buf, len, KW_DMA_FROM_DEVICE, &bus); (kw/dma_map.h) x.src = (uint32_t)cfg->res.base + UART_DATA;
 *           x.dst = bus; x.len = len; x.dir = KW_DMA_DEV_TO_MEM; x.width = 1; x.burst = 1; x.flags = 0; kw_dma_start(cfg->dma,
 *           cfg->dma_chan, &x); <주변 장치의 DMA 요청을 켠다> ... 컨트롤러의 인터럽트 핸들러가 done(arg, status)를 호출해
 *           스레드를 깨운다 ... <주변 장치의 DMA 요청을 끈다> r = kw_dma_stop(cfg->dma, cfg->dma_chan, &left); 종료 결과를
 *           확인하고 아직 실행 중이면 끝낸다. kw_dma_unmap(buf, len, KW_DMA_FROM_DEVICE, bus); if (r == KW_ETIMEOUT) 하드웨어가
 *           정지를 확인하지 않았다. 더는 DMA를 쓰지 않는다. kw_dma_release(cfg->dma, cfg->dma_chan); 요청은 꺼 둔 채 채널을
 *           반납한다. 컨트롤러, 채널, 요청선은 사용자의 devicetree 노드에서 지정한다. dmas = <&dma0 CHANNEL REQUEST>; ->
 *           cfg->dma, cfg->dma_chan, cfg->dma_req 주소는 32비트 버스 주소다. 버퍼 소유자가 시작 전에 매핑하고 전송이 끝난 뒤
 *           해제한다. kw_dma_start()가 오류를 반환하거나 kw_dma_stop()이 KW_ETIMEOUT 이외의 값을 반환하면 전송이 끝난 것이다.
 *           KW_ETIMEOUT 뒤에는 kw_dma_stop()에 적은 조건을 만족하는 주변 장치 전송의 버퍼만 돌려받는다. 주변 장치의 데이터
 *           레지스터는 레지스터 주소로 지정하며 절대 매핑하지 않는다. 잠금 규칙. 컨트롤러마다 스핀락이 하나 있다. 아래 함수는
 *           모두 이 락을 잡고 완료 콜백도 락을 잡은 채 호출한다. 따라서 세 가지 규칙을 지킨다. 1. 콜백은 짧게 실행하고 블록하지
 *           않으며 같은 컨트롤러의 kw_dma_*() 함수를 호출하지 않는다. 상태를 기록하고 kw_drv_wake()나 kw_sem_give()로 스레드를
 *           깨운다. 2. 사용자는 콜백이 잡는 스핀락을 잡고 있는 동안 kw_dma_*() 함수를 호출하지 않는다. 컨트롤러 락을 먼저 잡고
 *           사용자 락을 나중에 잡는다. 3. kw_dma_stop()이나 kw_dma_release()가 반환하면 해당 채널의 콜백은 실행 중이지 않으며
 *           정지한 전송에 대해 다시 호출되지 않는다. 하드웨어가 이미 전송을 마쳤지만 아직 콜백을 호출하지 않은 경우에도 같다.
 *           정지할 때 그 완료를 처리하고 left = 0으로 알린다. 대기 규칙. 여기 있는 함수는 모두 블록하지 않는다. kw_dma_start(),
 *           kw_dma_stop()과 인터럽트 핸들러는 하드웨어가 아직 정지를 확인하지 않았거나 명령을 받지 않았을 때만 락을 잡고
 *           인터럽트를 마스킹한 채 바쁜 대기를 한다. 한 번 호출할 때 최대 KW_CFG_DMA_TIMEOUT_US만 기다린다. 핸들러는 대기가
 *           필요한 각 채널에 이 한도를 적용한다. 하드웨어가 정상이면 버스 몇 사이클 안에 응답한다.
 */
#ifndef KW_DRIVERS_DMA_H
#define KW_DRIVERS_DMA_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/device.h>
#include <kw/drv_os.h>

/* ---- one transfer ---------------------------------------------------------------------------------
 * 전송 한 건 */

/**
 * \~english @brief Values of kw_dma_xfer.dir, the same as in Linux' enum dma_transfer_direction.
 * \~korean  @brief kw_dma_xfer.dir 값.
 *           Linux의 enum dma_transfer_direction과 같다.
 */
#define KW_DMA_MEM_TO_MEM   0u  /**<
     * \~english @brief memory to memory: no request line, runs as fast as the bus allows
     * \~korean  @brief 메모리 간 전송.
     *           요청선 없이 버스가 허용하는 최대 속도로 옮긴다.
     */
#define KW_DMA_MEM_TO_DEV   1u  /**<
     * \~english @brief memory to the data register of a peripheral, paced by its request line
     * \~korean  @brief 메모리에서 주변 장치의 데이터 레지스터로 보낸다.
     *           주변 장치의 요청선에 맞춰 전송한다.
     */
#define KW_DMA_DEV_TO_MEM   2u  /**<
     * \~english @brief the data register of a peripheral to memory, paced by its request line
     * \~korean  @brief 주변 장치의 데이터 레지스터에서 메모리로 받는다.
     *           주변 장치의 요청선에 맞춰 전송한다.
     */

/**
 * \~english @brief Bits of kw_dma_xfer.flags.
 *           An unknown bit, or one the build has not enabled: KW_ENOTSUP.
 * \~korean  @brief kw_dma_xfer.flags의 비트.
 *           알 수 없거나 빌드에서 끈 비트가 있으면 KW_ENOTSUP을 반환한다.
 */
#define KW_DMA_F_SRC_FIXED  0x01u   /**<
     * \~english @brief a MEMORY source does not advance: the unit at src is sent len / width times
     * \~korean  @brief 메모리 쪽 원본 주소를 고정한다.
     *           src의 한 단위를 len / width번 보낸다.
     */
#define KW_DMA_F_DST_FIXED  0x02u   /**<
     * \~english @brief a MEMORY destination does not advance: every unit is written to dst (discard)
     * \~korean  @brief 메모리 쪽 목적지 주소를 고정한다.
     *           모든 단위를 dst에 덮어쓴다(버리기).
     */
#define KW_DMA_F_CYCLIC     0x04u   /**<
     * \~english @brief ring: at the end the transfer starts again at src / dst, until kw_dma_stop().
     *           done(arg, KW_OK) says that one or more rounds have ended since the last call (DMA-330: exactly one; PL080 and
     *           DMA-250 report rounds that end before the handler runs as one): the position comes from kw_dma_status(), never
     *           from counting callbacks. Needs KW_CFG_DMA_CYCLIC = 1
     * \~korean  @brief 링 전송.
     *           끝에 이르면 src / dst에서 다시 시작하며 kw_dma_stop()까지 반복한다. done(arg, KW_OK)는 지난 호출 뒤 한 바퀴 이상
     *           끝났다는 뜻이다. DMA-330은 정확히 한 바퀴씩 알린다. PL080과 DMA-250은 핸들러 실행 전에 끝난 여러 바퀴를 한 번에
     *           알린다. 위치는 콜백 횟수로 세지 말고 kw_dma_status()로 확인한다. KW_CFG_DMA_CYCLIC = 1이 필요하다.
     */
#define KW_DMA_F_DEV_FC     0x08u   /**<
     * \~english @brief reserved (the peripheral decides the length).
     *           Always KW_ENOTSUP
     * \~korean  @brief 예약됨(주변 장치가 길이를 결정).
     *           항상 KW_ENOTSUP을 반환한다.
     */

/**
 * \~english @brief One transfer.
 *           Storage of the caller; kw_dma_start() reads it and keeps no pointer to it. The data register of a peripheral (dst of
 *           KW_DMA_MEM_TO_DEV, src of KW_DMA_DEV_TO_MEM) never advances, whatever the flags say.
 * \~korean  @brief 전송 한 건.
 *           호출자가 저장 공간을 관리한다. kw_dma_start()는 내용만 읽고 포인터를 보관하지 않는다. 플래그와 관계없이 주변 장치의
 *           데이터 레지스터 주소(KW_DMA_MEM_TO_DEV의 dst, KW_DMA_DEV_TO_MEM의 src)는 고정이다.
 */
struct kw_dma_xfer {            /**<
     * \~english @brief 16 bytes, no padding
     * \~korean  @brief 패딩 없이 16바이트
     */
    uint32_t src;               /**<
         * \~english @brief bus address of the first source unit (memory: from kw_dma_map())
         * \~korean  @brief 원본 첫 단위의 버스 주소.
         *           메모리라면 kw_dma_map()에서 얻는다.
         */
    uint32_t dst;               /**<
         * \~english @brief bus address of the first destination unit
         * \~korean  @brief 목적지 첫 단위의 버스 주소
         */
    uint32_t len;               /**<
         * \~english @brief bytes to move: not 0, a multiple of width.
         *           Longest transfer: PL080 (KW_CFG_PL080_LLI + 1) x 4,095 units (when it needs several blocks, each is rounded
         *           down to whole bursts); DMA-330 65,791 bursts; DMA-250 no limit
         * \~korean  @brief 옮길 바이트 수.
         *           0이 아닌 width의 배수다. 최대 전송량은 PL080에서 (KW_CFG_PL080_LLI + 1) x 4,095단위(여러 블록이 필요하면 각
         *           블록을 버스트의 정수배로 내림), DMA-330에서 65,791버스트다. DMA-250은 제한이 없다.
         */
    uint8_t  dir;               /**<
         * \~english @brief KW_DMA_MEM_TO_MEM, KW_DMA_MEM_TO_DEV or KW_DMA_DEV_TO_MEM
         * \~korean  @brief KW_DMA_MEM_TO_MEM, KW_DMA_MEM_TO_DEV 또는 KW_DMA_DEV_TO_MEM
         */
    uint8_t  width;             /**<
         * \~english @brief bytes per unit, on BOTH sides: 1, 2 or 4; 8 on a controller with a 64-bit data bus (DMA-330, DMA-250).
         *           src, dst and len are multiples of it
         * \~korean  @brief 양쪽 모두에 적용할 단위당 바이트 수.
         *           1, 2, 4를 쓰며 64비트 데이터 버스가 있는 컨트롤러(DMA-330, DMA-250)는 8도 쓴다. src, dst, len은 이 값의
         *           배수다.
         */
    uint8_t  burst;             /**<
         * \~english @brief peripheral transfers: the units the controller moves for ONE burst request of the peripheral.
         *           It must be a value that kw_dma_burst() returns for this width (0 = 1), and the request threshold of the
         *           peripheral must be the same number; any other value is KW_EINVAL, it is never rounded. Memory to memory: an
         *           upper limit for the bus burst (PL080), else unused
         * \~korean  @brief 주변 장치 전송에서 버스트 요청 한 번에 컨트롤러가 옮기는 단위 수.
         *           이 width에 대해 kw_dma_burst()가 반환할 수 있는 값이어야 한다(0 = 1). 주변 장치의 요청 임계값도 이 수와
         *           같아야 한다. 다른 값은 반올림하지 않고 KW_EINVAL로 처리한다. 메모리 간 전송에서는 PL080의 버스 버스트
         *           상한이며 다른 컨트롤러는 쓰지 않는다.
         */
    uint8_t  flags;             /**<
         * \~english @brief KW_DMA_F_*
         * \~korean  @brief KW_DMA_F_* 플래그
         */
};

#define KW_DMA_BUSY 1           /**<
     * \~english @brief kw_dma_status(): a transfer is running on the channel
     * \~korean  @brief kw_dma_status()에서 해당 채널이 전송 중이라는 뜻이다.
     */

/* ---- calls of a consumer ---------------------------------------------------------------------------
 * 사용자가 호출하는 함수 */

/**
 * \~english @brief Claim channel `chan` of controller `dev` for the caller.
 *             dev   the controller: cfg->dma of the consumer.
 *             chan  channel number, cell 0 of the `dmas` entry: below the channel count of the hardware and below
 *                   KW_CFG_DMA_CHANNELS.
 *             req   cell 1 of the `dmas` entry, 0..255. Its meaning belongs to the controller: PL080 request line 0..15; DMA-330
 *                   peripheral request interface 0..31; DMA-250 priority of the channel 0..15 (15 = most urgent). Its range is
 *                   checked by kw_dma_start(); unused for memory to memory on PL080 and DMA-330.
 *             done  called when a transfer of this channel ends by itself. status KW_OK: every byte was moved (a ring: one or
 *                   more rounds). KW_EIO: the controller reported a bus error or a fault; the transfer has ended and how much it
 *                   moved is unknown. Not called for a transfer that kw_dma_stop() ended. Runs in interrupt context, or inside
 *                   kw_dma_poll() / kw_dma_wait(), with the controller's lock held (rules 1 to 3 at the top). NULL: no callback,
 *                   ask kw_dma_status().
 *           arg   handed to done(). Returns KW_OK; KW_EINVAL (no such channel, req above 255); KW_EBUSY (the channel is claimed,
 *                 or it is lost, see kw_dma_release(), and its hardware still does not stop: found out by a busy-wait of at most
 *                 KW_CFG_DMA_TIMEOUT_US, lock held); KW_ENODEV (the controller is not ready). A lost channel that has stopped is
 *                 taken over. While a channel is claimed the controller cannot be removed. Context: thread or boot.
 * \~korean  @brief 호출자가 쓸 컨트롤러 `dev`의 채널 `chan`을 확보한다.
 *           dev는 컨트롤러로, 사용자의 cfg->dma다. chan은 `dmas` 항목의 셀 0에 적힌 채널 번호다. 하드웨어의 채널 수와
 *           KW_CFG_DMA_CHANNELS보다 작아야 한다. req는 `dmas` 항목의 셀 1이며 범위는 0..255다. PL080에서는 요청선 0..15,
 *           DMA-330에서는 주변 장치 요청 인터페이스 0..31, DMA-250에서는 채널 우선순위 0..15(15가 가장 급함)다. kw_dma_start()가
 *           범위를 검사한다. PL080과 DMA-330의 메모리 간 전송에서는 쓰지 않는다. done은 이 채널의 전송이 스스로 끝날 때 호출한다.
 *           status가 KW_OK면 모든 바이트를 옮겼다(링은 한 바퀴 이상). KW_EIO면 컨트롤러가 버스 오류나 폴트를 보고했다. 전송은
 *           끝났고 얼마나 옮겼는지는 알 수 없다. kw_dma_stop()으로 끝냈다면 호출하지 않는다. 인터럽트 문맥 또는 kw_dma_poll() /
 *           kw_dma_wait() 안에서 컨트롤러 락을 잡은 채 실행한다(맨 위 규칙 1~3). NULL이면 콜백이 없으므로 kw_dma_status()로
 *           확인한다. arg는 done()에 전달한다. 성공하면 KW_OK, 채널이 없거나 req가 255를 넘으면 KW_EINVAL, 이미 확보한 채널이거나
 *           잃어버린 채널(kw_dma_release() 참고)의 하드웨어가 아직 멈추지 않았으면 KW_EBUSY, 컨트롤러가 준비되지 않았으면
 *           KW_ENODEV를 반환한다. 멈췄는지는 락을 잡고 최대 KW_CFG_DMA_TIMEOUT_US 동안 바쁜 대기로 확인한다. 잃어버린 채널이
 *           멈췄다면 인계받는다. 확보한 채널이 있으면 컨트롤러를 제거할 수 없다. 스레드나 부팅 중에 호출한다.
 */
int kw_dma_request(const struct kw_device *dev, uint32_t chan, uint32_t req,
                   void (*done)(void *arg, int status), void *arg);

/**
 * \~english @brief Give a claimed channel back.
 *           A running transfer is stopped first, as by kw_dma_stop(), and no other thread can start one in between. The channel
 *           has left the caller when the call returns, whatever the result: no callback of it runs or will be called, and the
 *           caller makes no further call for it. Returns KW_OK; KW_EINVAL (not claimed); KW_EPERM: as for kw_dma_stop(), the one
 *           result that changes nothing; KW_ETIMEOUT: the hardware did not confirm the stop. The class keeps the channel as lost:
 *           nobody can start it, its controller can be neither suspended nor removed until a kw_dma_request() for it finds it
 *           stopped, and the buffers of the transfer follow the rule at kw_dma_stop(). Context: thread or boot.
 * \~korean  @brief 확보한 채널을 반납한다.
 *           전송 중이면 먼저 kw_dma_stop()처럼 멈추며 그사이에 다른 스레드가 전송을 시작할 수 없다. 반환하면 결과와 관계없이
 *           채널은 호출자의 손을 떠난다. 실행 중인 콜백도 앞으로 호출할 콜백도 없으며 호출자는 그 채널을 더는 사용하지 않는다.
 *           성공하면 KW_OK, 확보하지 않은 채널이면 KW_EINVAL이다. kw_dma_stop()과 마찬가지로 KW_EPERM일 때만 아무것도 바뀌지
 *           않는다. KW_ETIMEOUT이면 하드웨어가 정지를 확인하지 않았다. 클래스는 이 채널을 잃어버린 상태로 유지한다. 누구도 이
 *           채널을 시작할 수 없고 kw_dma_request()가 정지를 확인할 때까지 컨트롤러를 절전 상태로 바꾸거나 제거할 수 없다. 버퍼는
 *           kw_dma_stop()의 규칙을 따른다. 스레드나 부팅 중에 호출한다.
 */
int kw_dma_release(const struct kw_device *dev, uint32_t chan);

/**
 * \~english @brief The burst to use for a peripheral transfer: the largest number of units, not above `want`, that controller
 *           `dev` moves for one burst request when a unit has `width` bytes.
 *           A controller has only a few such values (PL080: 1, 4, 8 .. 128; DMA-330: 1, 2, 4, 8, 16 as far as its FIFO share
 *           allows, in bytes and, because units for a fixed address are not packed, in units; DMA-250: 1, or 1, 2, 4 .. 128 with
 *           kw,trigger-blocks), and a derived chip may have other ones. A consumer asks once (in its probe), programs the request
 *           threshold of its peripheral to the result and passes the result as kw_dma_xfer.burst. A peripheral whose threshold
 *           differs from the burst of the controller stalls at the end of a transfer or is served without a request.
 *             width  bytes per unit: 1, 2, 4 or 8.
 *           want   the most the peripheral can do (its FIFO depth, or the threshold it would like); 0 = 1. Returns 1 .. 128; 1
 *                  also for a controller whose probe has failed. With a result above 1, a length that is no multiple of it leaves
 *                  a tail that the controller serves by single requests (PL080 receive, DMA-330) or by one shorter burst (PL080
 *                  transmit; DMA-330 with arm,pl330-periph-burst): a peripheral without single requests gets lengths that are
 *                  multiples. DMA-330 r1p0 and r1p1: see the erratum at kw_dma_stop() before a transfer with a result above 1 is
 *                  stopped. Context: any, behind a kw_dma_request() that has succeeded; reads no register.
 * \~korean  @brief 주변 장치 전송에 쓸 버스트 크기.
 *           한 단위가 `width`바이트일 때 컨트롤러 `dev`가 버스트 요청 한 번에 옮기는 단위 수 중 `want` 이하인 최댓값이다.
 *           컨트롤러마다 몇 가지 값만 지원한다. PL080은 1, 4, 8 .. 128이다. DMA-330은 할당된 FIFO 용량 안에서 1, 2, 4, 8, 16이다.
 *           고정 주소에 대한 단위들은 하나로 묶지 않으므로 바이트 수와 단위 수 모두 용량 안에 들어야 한다. DMA-250은 1이며
 *           kw,trigger-blocks가 있으면 1, 2, 4 .. 128이다. 파생 칩은 다를 수 있다. 사용자는 probe에서 한 번 물어보고 그 결과로
 *           주변 장치의 요청 임계값을 설정한 뒤 kw_dma_xfer.burst로도 전달한다. 임계값이 컨트롤러의 버스트 크기와 다르면 전송
 *           끝에서 멈추거나 요청 없이 전송한다. width는 한 단위의 바이트 수로 1, 2, 4, 8이다. want는 주변 장치가 감당하는
 *           최댓값(FIFO 깊이나 원하는 임계값)이다. 0 = 1이다. 1 .. 128을 반환하며 probe가 실패한 컨트롤러도 1을 반환한다. 결과가
 *           1보다 크고 길이가 그 배수가 아니면 남은 부분은 단일 요청들(PL080 수신, DMA-330)이나 짧은 버스트 하나(PL080 송신,
 *           arm,pl330-periph-burst가 있는 DMA-330)로 처리한다. 단일 요청이 없는 주변 장치에는 버스트 크기의 배수인 길이만 준다.
 *           DMA-330 r1p0과 r1p1에서 결과가 1을 넘는 전송을 정지하기 전에는 kw_dma_stop()의 정오표를 참고한다. kw_dma_request()
 *           성공 후 어느 문맥에서나 호출할 수 있다. 레지스터를 읽지 않는다.
 */
uint32_t kw_dma_burst(const struct kw_device *dev, uint32_t width, uint32_t want);

/**
 * \~english @brief Start one transfer on a claimed, idle channel.
 *           For a peripheral transfer, start the channel first and switch the peripheral's DMA request on afterwards. Returns
 *             KW_OK       the hardware runs; exactly one of done() and kw_dma_stop() will end the transfer;
 *             KW_EINVAL   x is NULL, unclaimed channel, unknown dir, zero len, misaligned len, src or dst, width outside 1, 2, 4, 8
 *                         or wider than the controller's bus; req out of the controller's range; a peripheral transfer whose
 *                         burst is not a value of kw_dma_burst(); a ring that the controller cannot run as one command (DMA-250
 *                         above 65,280 units); a memory address that advances beyond 0xFFFFFFFF;
 *             KW_EGUARD   a memory side is no memory that a bus master may touch in this direction, or on the host not mapped:
 *                         kw_dma_ram_ok(). kw_dma_map() refuses such a buffer, so somebody went around it or memory is corrupt.
 *                         Or the device side lies in a register block that is closed to DMA: that of an eMMC host, of an SPI
 *                         controller with a flash, or of a DMA controller (devicetree_report.txt lists them); the data of a flash
 *                         go through kw/drivers/flash.h. A trip (kw/guard.h), after which nobody writes to storage until a reset;
 *             KW_ENOTSUP  a flag that is unknown or not built in; a peripheral transfer on a DMA-250 without trigger inputs;
 *             KW_EBUSY    a transfer is running on the channel, or its hardware has not stopped yet;
 *             KW_ENOMEM   the transfer is longer than the controller can describe now: PL080 without enough free list items
 *                         (KW_CFG_PL080_LLI), DMA-330 above 65,791 bursts;
 *             KW_ENODEV   the controller is suspended or has failed;
 *             KW_ETIMEOUT, KW_EIO  the controller did not accept the start (DMA-330: the debug interface was busy
 *                         and nothing was written; manager fault).
 *           After any error the transfer has not started, will not start later, and done() will not be called (KW_EBUSY: what the
 *           channel was doing before goes on). DMA-330: a start whose DMAGO was written and not taken in time returns KW_OK. The
 *           transfer moves no data or all of it; kw_dma_stop() answers KW_ETIMEOUT until the controller has taken the
 *           instruction, then KW_EIO. Never blocks; busy-waits (at most KW_CFG_DMA_TIMEOUT_US in total, lock held) only when the
 *           hardware does not answer at once. Context: thread, boot, or an interrupt handler, but never from done() of the same
 *           controller.
 * \~korean  @brief 확보한 유휴 채널에서 전송 한 건을 시작한다.
 *           주변 장치 전송이면 채널을 먼저 시작하고 주변 장치의 DMA 요청을 켠다. KW_OK면 하드웨어가 실행 중이며 done()과
 *           kw_dma_stop() 중 정확히 하나가 전송을 끝낸다. KW_EINVAL이 되는 경우는 x가 NULL, 확보하지 않은 채널, 알 수 없는 dir, 길이
 *           len이 0, len이나 src 또는 dst가 width의 배수가 아닌 경우, width가 1, 2, 4, 8 이외의 값이거나 컨트롤러 버스보다 넓은
 *           경우, req가 컨트롤러 범위를 벗어난 경우, 주변 장치의 burst가 kw_dma_burst()에서 나올 수 없는 값인 경우, 명령 하나로
 *           실행할 수 없는 링(DMA-250은 65,280단위 초과), 메모리 주소가 증가해 0xFFFFFFFF를 넘는 경우다. KW_EGUARD면 메모리 쪽이
 *           해당 방향으로 버스 마스터가 접근할 수 없는 영역이거나 호스트에서 매핑되지 않았다(kw_dma_ram_ok()). kw_dma_map()이
 *           이런 버퍼를 거부하므로 누군가 매핑을 건너뛰었거나 메모리가 손상된 것이다. 장치 쪽이 DMA 접근을 막은 레지스터 블록에
 *           있어도 같은 오류가 난다. eMMC 호스트, 플래시가 달린 SPI 컨트롤러, DMA 컨트롤러의 블록이
 *           해당한다(devicetree_report.txt 참조). 플래시 데이터는 kw/drivers/flash.h를 거친다. 이 오류는 보호 장치(kw/guard.h)를
 *           발동해 리셋할 때까지 저장 장치 쓰기를 모두 막는다. 알 수 없거나 빌드에 포함되지 않은 플래그, 트리거 입력이 없는
 *           DMA-250의 주변 장치 전송은 KW_ENOTSUP이다. 채널이 전송 중이거나 하드웨어가 아직 멈추지 않았으면 KW_EBUSY다. 현재
 *           컨트롤러가 기술할 수 있는 길이를 넘으면 KW_ENOMEM이다. PL080은 빈 목록 항목(KW_CFG_PL080_LLI)이 부족한 경우,
 *           DMA-330은 65,791버스트를 넘는 경우다. 컨트롤러가 절전 상태이거나 고장 났으면 KW_ENODEV다. 시작을 받아들이지 않으면
 *           KW_ETIMEOUT 또는 KW_EIO다. DMA-330에서는 디버그 인터페이스가 바빠 아무것도 쓰지 못했거나 매니저 폴트가 난 경우다.
 *           어떤 오류든 새 전송은 시작되지 않았고 나중에도 시작되지 않으며 done()도 호출하지 않는다. KW_EBUSY이면 원래 작업은
 *           계속된다. DMA-330에서 DMAGO를 썼지만 제때 받아들이지 못한 경우에는 KW_OK를 반환한다. 데이터가 전혀 이동하지 않거나
 *           전부 이동한다. 컨트롤러가 명령을 받아들일 때까지 kw_dma_stop()은 KW_ETIMEOUT을 반환하고 그 뒤에는 KW_EIO를 반환한다.
 *           블록하지 않는다. 하드웨어가 바로 응답하지 않을 때만 락을 잡은 채 합계 최대 KW_CFG_DMA_TIMEOUT_US 동안 바쁜 대기를
 *           한다. 스레드, 부팅 중, 인터럽트 핸들러에서 호출할 수 있다. 같은 컨트롤러의 done()에서는 절대 호출하지 않는다.
 */
int kw_dma_start(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x);

/**
 * \~english @brief End the transfer of a channel now and report how it ended.
 *           A running transfer is aborted, and the call waits until the hardware has stopped (busy-wait, at most
 *           KW_CFG_DMA_TIMEOUT_US in total, lock held). done() is not called for a transfer that this call ends.
 *           left  NULL, or where to store, when the result is KW_OK, the bytes of the transfer that were NOT written to the
 *                 destination. With any other result *left is not written: preset it with the length to read "nothing was moved".
 *                 0 = nothing is left: every byte was written, whether done() has been called for it or not (a completion that
 *                 the handler had not served yet is consumed by this call and done() will not come), or no transfer was running.
 *                 Units the controller had read but not yet written are lost and count as not written (PL080: at most 16 bytes;
 *                 DMA-330: one burst; DMA-250: its FIFO); for KW_DMA_DEV_TO_MEM switch the request of the peripheral off before
 *                 the stop. Precision. PL080: to the unit. DMA-330: exact for a peripheral transfer that waited for a request, as
 *                 a receive does whose data have stopped to come. Else the value may count data as not written that have been
 *                 written, never the other way round: one burst of a peripheral transfer; of a copy as many bursts as the write
 *                 queue of the controller holds, 1 to 16. With a fixed address on the memory side (KW_DMA_F_SRC_FIXED,
 *                 KW_DMA_F_DST_FIXED) it is the whole length unless the transfer was complete. DMA-250: what the hardware reads
 *                 back, which its manual calls an approximation. DMA-330 r1p0 and r1p1 (erratum 784573): behind a stop of a
 *                 transfer with a burst above 1 that waited for a request, the controller ignores the single requests of that
 *                 peripheral until it raises a burst request. A following transfer that is shorter than one burst then never
 *                 ends. On these revisions use burst 1 for a peripheral whose transfers are stopped, or lengths of at least one
 *                 burst. Returns
 *             KW_OK       the channel is idle: the transfer was stopped by this call, or it had completed (done(KW_OK) has run),
 *                         or there was none;
 *             KW_EIO      the channel is idle and the transfer ended with an error: reported by done(KW_EIO) before this call, or
 *                         found pending in the hardware by this call (then done() is not called). How much was moved is unknown;
 *             KW_ETIMEOUT the hardware did not confirm the abort: the channel stays busy. The buffer of a peripheral
 *                         transfer whose request the consumer switched off at the peripheral before this call, and
 *                         keeps off, is the consumer's again: the controller has had the time of this call to write
 *                         what it had loaded and gets nothing more. Every other buffer may still be read and
 *                         written: keep it mapped. Call again, or release the channel;
 *             KW_EINVAL   not claimed;
 *           KW_EPERM    the data of a flash go through this channel now, and the caller does not hold the bus of its SPI
 *                       controller: nothing has changed. Else the driver of the flash would take a page that was cut for a
 *                       complete one. Context: as kw_dma_start().
 * \~korean  @brief 채널의 전송을 즉시 끝내고 결과를 알린다.
 *           실행 중이면 중단하고 하드웨어가 멈출 때까지 락을 잡은 채 합계 최대 KW_CFG_DMA_TIMEOUT_US 동안 바쁜 대기를 한다. 이
 *           호출로 끝낸 전송에는 done()을 호출하지 않는다. left는 NULL이거나 결과가 KW_OK일 때 목적지에 쓰지 못한 바이트 수를
 *           저장할 곳이다. 다른 결과이면 *left를 바꾸지 않는다. 아무것도 옮기지 못한 것으로 처리하려면 미리 전송 길이를 넣어
 *           둔다. 0은 남은 바이트가 없다는 뜻이다. done() 호출 여부와 관계없이 다 썼거나 실행 중인 전송이 없었다. 핸들러가 아직
 *           처리하지 않은 완료는 여기서 처리하며 나중에 done()을 호출하지 않는다. 컨트롤러가 읽었지만 쓰지 못한 단위는 사라지며
 *           미기록분에 포함된다(PL080은 최대 16바이트, DMA-330은 한 버스트, DMA-250은 FIFO 분량). KW_DMA_DEV_TO_MEM이면 정지 전에
 *           주변 장치의 요청을 끈다. 정밀도. PL080은 한 단위까지 정확하다. DMA-330은 데이터가 더 들어오지 않는 수신처럼 주변
 *           장치의 요청을 기다리던 전송이면 정확하다. 그 밖에는 이미 쓴 데이터를 미기록으로 셀 수 있으나 그 반대는 없다. 주변
 *           장치 전송이면 한 버스트, 복사라면 컨트롤러 쓰기 큐에 들어갈 수 있는 1~16버스트다. 메모리 쪽 주소가
 *           고정(KW_DMA_F_SRC_FIXED, KW_DMA_F_DST_FIXED)이면 완료된 경우를 제외하고 전체 길이다. DMA-250은 하드웨어에서 읽은
 *           값이며 설명서에서는 근삿값이라 한다. DMA-330 r1p0과 r1p1(정오표 784573)에서는 버스트가 1보다 큰 전송이 요청을
 *           기다리다가 정지하면 컨트롤러가 해당 주변 장치에서 버스트 요청을 올릴 때까지 단일 요청을 무시한다. 그러면 다음 전송이
 *           한 버스트보다 짧을 경우 끝나지 않는다. 이 리비전에서 전송을 중간에 멈추는 주변 장치는 버스트를 1로 설정하거나 길이를
 *           한 버스트 이상으로 한다. KW_OK면 채널이 유휴 상태다. 이 호출이 정지했거나 이미 완료되어 done(KW_OK)가 실행됐거나
 *           전송이 없었다. KW_EIO면 채널이 유휴 상태이고 전송은 오류로 끝났다. 이 호출 전에 done(KW_EIO)로 보고했거나 이 호출이
 *           하드웨어에 남은 오류를 찾은 경우다. 후자에는 done()을 호출하지 않는다. 전송량은 알 수 없다. KW_ETIMEOUT이면
 *           하드웨어가 중단을 확인하지 않아 채널은 계속 사용 중이다. 사용자가 이 호출 전에 주변 장치에서 요청을 끄고 계속 꺼 두면
 *           그 주변 장치 전송의 버퍼는 다시 사용자의 것이다. 컨트롤러가 이 호출 동안 이미 읽은 데이터를 쓸 시간이 있었고 더 받을
 *           데이터가 없기 때문이다. 다른 버퍼는 여전히 읽거나 쓸 수 있으므로 매핑을 유지한다. 다시 호출하거나 채널을 반납한다.
 *           확보하지 않았으면 KW_EINVAL이다. 이 채널로 플래시 데이터를 옮기는 중인데 호출자가 해당 SPI 컨트롤러의 버스를 잡지
 *           않았다면 KW_EPERM이며 아무것도 바꾸지 않는다. 그렇지 않으면 플래시 드라이버가 도중에 끊긴 페이지를 온전한 페이지로
 *           오인한다. 호출 문맥은 kw_dma_start()와 같다.
 */
int kw_dma_stop(const struct kw_device *dev, uint32_t chan, uint32_t *left);

/**
 * \~english @brief State of a channel.
 *           left  NULL, or where to store the bytes not yet written to the destination: while a transfer runs a snapshot taken
 *                 during the call, with the precision given at kw_dma_stop() (DMA-330: the whole length until its thread has
 *                 loaded the addresses, and when the memory side has a fixed address); 0 when the channel is idle. Returns
 *                 KW_DMA_BUSY (a transfer runs); KW_OK (idle: the last transfer completed, was stopped, or there was none);
 *                 KW_EIO (idle: the last transfer ended with an error); KW_EINVAL (not claimed). Context: any.
 * \~korean  @brief 채널 상태.
 *           left는 NULL이거나 목적지에 아직 쓰지 않은 바이트 수를 저장할 곳이다. 전송 중이면 호출 도중의 한 시점에서 읽으며
 *           정밀도는 kw_dma_stop() 설명과 같다. DMA-330은 해당 스레드가 주소를 읽기 전이거나 메모리 쪽 주소가 고정이면 전체
 *           길이다. 유휴 상태에서는 0이다. 전송 중이면 KW_DMA_BUSY, 유휴 상태로 마지막 전송이 완료됐거나 정지했거나 없었으면
 *           KW_OK, 유휴 상태로 마지막 전송이 오류로 끝났으면 KW_EIO, 확보하지 않은 채널이면 KW_EINVAL을 반환한다. 어느 문맥에서나
 *           호출할 수 있다.
 */
int kw_dma_status(const struct kw_device *dev, uint32_t chan, uint32_t *left);

/**
 * \~english @brief Do the work of the controller's interrupt handler once, in the caller's context: for code that runs before the
 *           scheduler and for waits that poll (pass a service function that calls this to kw_drv_wait()).
 *           Callbacks of finished transfers run inside. A controller that is not ready (suspended, failed, removed) is not
 *           touched, because its clock may be off: the result is 0. Returns 1 (a transfer ended, a ring finished a round, or a
 *           fault was removed) or 0. Context: any, but never from done() of the same controller.
 * \~korean  @brief 호출자 문맥에서 컨트롤러의 인터럽트 핸들러가 하는 일을 한 번 처리한다.
 *           스케줄러가 시작되기 전이나 폴링으로 기다릴 때 쓴다. kw_drv_wait()에 이 함수를 부르는 서비스 함수를 넘긴다. 끝난
 *           전송의 콜백도 여기서 실행한다. 절전, 실패, 제거로 준비되지 않은 컨트롤러는 클록이 꺼져 있을 수 있어 건드리지 않고 0을
 *           반환한다. 전송이 끝나거나 링이 한 바퀴 돌았거나 폴트를 해소했으면 1, 아니면 0을 반환한다. 어느 문맥에서나 호출할 수
 *           있으나 같은 컨트롤러의 done()에서는 절대 호출하지 않는다.
 */
int kw_dma_poll(const struct kw_device *dev);

/**
 * \~english @brief Poll until the channel is idle: kw_dma_poll(), kw_dma_status(), 1 us of kw_drv_udelay(), again.
 *           timeout_us  microseconds after which the transfer is stopped as by kw_dma_stop(). Returns KW_OK (complete; when the
 *                       completion is only found by the final stop, done() is not called); KW_EIO (ended with an error);
 *                       KW_ETIMEOUT (not finished in time: stopped. If kw_dma_status() still says KW_DMA_BUSY, the hardware did
 *                       not confirm the stop: see kw_dma_stop()); KW_EINVAL (not claimed); KW_EPERM (not finished in time, and
 *                       not stopped: see kw_dma_stop()). Busy-waits. Context: boot, or a thread.
 * \~korean  @brief 채널이 유휴 상태가 될 때까지 kw_dma_poll(), kw_dma_status(), kw_drv_udelay()로 1 us 대기를 반복한다.
 *           timeout_us 마이크로초가 지나면 kw_dma_stop()과 같이 전송을 정지한다. 완료하면 KW_OK다. 마지막 정지에서야 완료를
 *           확인하면 done()을 호출하지 않는다. 오류로 끝나면 KW_EIO, 제시간에 끝나지 않아 정지하면 KW_ETIMEOUT이다.
 *           kw_dma_status()가 여전히 KW_DMA_BUSY이면 하드웨어가 정지를 확인하지 않았다(kw_dma_stop() 참고). 확보하지 않았으면
 *           KW_EINVAL, 제시간에 끝나지 않았고 정지도 하지 않았으면 KW_EPERM이다(kw_dma_stop() 참고). 바쁜 대기를 한다. 부팅
 *           중이나 스레드에서 호출한다.
 */
int kw_dma_wait(const struct kw_device *dev, uint32_t chan, uint32_t timeout_us);

/* ---- for the drivers of controllers ----------------------------------------------------------------
 * 컨트롤러 드라이버용 */

/**
 * \~english @brief Values of kw_dma_chan.state.
 * \~korean  @brief kw_dma_chan.state 값
 */
#define KW_DMA_CH_FREE  0u      /**<
     * \~english @brief not claimed
     * \~korean  @brief 확보하지 않음
     */
#define KW_DMA_CH_IDLE  1u      /**<
     * \~english @brief claimed, no transfer
     * \~korean  @brief 확보했으며 전송 없음
     */
#define KW_DMA_CH_BUSY  2u      /**<
     * \~english @brief a transfer runs (a ring stays here until it is stopped)
     * \~korean  @brief 전송 중(링은 정지할 때까지 이 상태)
     */
#define KW_DMA_CH_LOST  3u      /**<
     * \~english @brief released while the hardware did not confirm the stop: it belongs to nobody, counts as busy, and no
     *           callback is called for it
     * \~korean  @brief 하드웨어가 정지를 확인하지 않은 채 반납한 채널.
     *           소유자는 없고 사용 중으로 간주하며 콜백을 호출하지 않는다.
     */
_Static_assert(KW_DMA_CH_IDLE == 1u && KW_DMA_CH_BUSY == 2u && KW_DMA_CH_LOST == 3u, "dma_core.c compares these");

/**
 * \~english @brief One channel slot.
 *           Written under the controller's lock only.
 * \~korean  @brief 채널 slot 하나.
 *           컨트롤러 락을 잡았을 때만 쓴다.
 */
struct kw_dma_chan {            /**<
     * \~english @brief 12 bytes on a 32-bit CPU
     * \~korean  @brief 32비트 CPU에서 12바이트
     */
    void (*done)(void *arg, int status);    /**<
         * \~english @brief the consumer's callback or NULL
         * \~korean  @brief 사용자의 콜백 또는 NULL
         */
    void   *arg;
    uint8_t state;              /**<
         * \~english @brief KW_DMA_CH_*
         * \~korean  @brief KW_DMA_CH_* 상태
         */
    uint8_t req;                /**<
         * \~english @brief cell 1 of the consumer's reference
         * \~korean  @brief 사용자의 참조에 있는 셀 1
         */
    uint8_t flags;              /**<
         * \~english @brief KW_DMA_F_* of the running transfer
         * \~korean  @brief 진행 중인 전송의 KW_DMA_F_* 플래그
         */
    int8_t  result;             /**<
         * \~english @brief how the last transfer ended: KW_OK or KW_EIO.
         *           While one runs: KW_EIO once the driver has seen a fault of it but no stop that is confirmed; the stop then
         *           returns KW_EIO
         * \~korean  @brief 마지막 전송의 결과(KW_OK 또는 KW_EIO).
         *           전송 중에 드라이버가 폴트를 발견했으나 정지를 확인하지 못했다면 KW_EIO이며 정지할 때도 KW_EIO를 반환한다.
         */
};

/**
 * \~english @brief Bits of kw_dma_ctlr.marks.
 * \~korean  @brief kw_dma_ctlr.marks의 비트
 */
#define KW_DMA_M_ON     0x01u   /**<
     * \~english @brief set at the end of <driver>_hw_init(), taken away by suspend() and remove() with the lock held, before the
     *           clock goes off: without it the handler touches no register
     * \~korean  @brief <driver>_hw_init() 끝에서 설정한다.
     *           suspend()와 remove()는 락을 잡고 클록을 끄기 전에 지운다. 이 비트가 없으면 핸들러가 레지스터를 건드리지 않는다.
     */
#define KW_DMA_M_LATE   0x02u   /**<
     * \~english @brief a stop or a poll has done the work of an interrupt whose handler may still come
     * \~korean  @brief 정지나 폴링이 인터럽트 처리를 대신했다.
     *           핸들러가 뒤늦게 실행될 수 있다.
     */

/**
 * \~english @brief FIRST member of the data of every DMA controller driver: the class core finds it at dev->data.
 *           All zero before the first probe(), which is right for every member.
 * \~korean  @brief 모든 DMA 컨트롤러 드라이버 데이터의 첫 멤버.
 *           클래스 코어가 dev->data에서 찾는다. 첫 probe() 전에는 모두 0이며 모든 멤버에 맞는 초깃값이다.
 */
struct kw_dma_ctlr {            /**<
     * \~english @brief 12 + 12 x KW_CFG_DMA_CHANNELS bytes
     * \~korean  @brief 12 + 12 x KW_CFG_DMA_CHANNELS바이트
     */
    kw_drv_spin_t lock;         /**<
         * \~english @brief registers shared by the channels, the slots, the driver's own data
         * \~korean  @brief 채널들이 공유하는 레지스터, slot, 드라이버 자체 데이터
         */
    uint8_t nchan;              /**<
         * \~english @brief usable channels: min(hardware, KW_CFG_DMA_CHANNELS); set by <driver>_hw_init()
         * \~korean  @brief 쓸 수 있는 채널 수는 min(하드웨어 채널 수, KW_CFG_DMA_CHANNELS)다.
         *           <driver>_hw_init()에서 설정한다.
         */
    uint8_t bursts;             /**<
         * \~english @brief bit of value b (1, 2, 4 ..
         *           128) set: a peripheral burst of b units exists
         * \~korean  @brief 값이 b(1, 2, 4 ..
         *           128)인 비트가 켜져 있으면 주변 장치에 b단위 버스트를 쓸 수 있다.
         */
    uint16_t burst_bytes;       /**<
         * \~english @brief the most bytes one burst may hold, 0xFFFF = no limit; both set by hw_init
         * \~korean  @brief 한 버스트의 최대 바이트 수.
         *           0xFFFF면 제한 없음. 두 값 모두 hw_init에서 설정한다.
         */
    uint8_t marks;              /**<
         * \~english @brief KW_DMA_M_*
         * \~korean  @brief KW_DMA_M_* 비트
         */
    uint16_t pass;              /**<
         * \~english @brief not 0: kw_dma_start() is in start() of the driver now (KW_DMA_ISSUE); else 0, always in an image
         *           without a register block that is closed to DMA
         * \~korean  @brief 0이 아니면 kw_dma_start()가 드라이버의 start()를 실행 중이다(KW_DMA_ISSUE).
         *           그 밖에는 0이며 DMA 접근을 막은 레지스터 블록이 없는 이미지에서는 항상 0이다.
         */
    struct kw_dma_chan ch[KW_CFG_DMA_CHANNELS];
};

/**
 * \~english @brief Operations of a controller driver.
 *           All three are mandatory. The class core calls them with the controller's lock held, the channel claimed and (start)
 *           idle, (stop, left) busy; stop also when it is lost. They never block, busy-wait at most KW_CFG_DMA_TIMEOUT_US per
 *           call in total, and call no callback.
 * \~korean  @brief 컨트롤러 드라이버의 연산 세 가지.
 *           모두 필수다. 클래스 코어가 컨트롤러 락을 잡고 확보된 채널에 대해 호출한다. start는 유휴 상태에서, stop과 left는 사용
 *           중에 호출하며 stop은 잃어버린 채널에도 호출한다. 블록하지 않고 호출당 바쁜 대기는 합계 최대 KW_CFG_DMA_TIMEOUT_US다.
 *           콜백을 호출하지 않는다.
 */
struct kw_dma_ops {
    /**
     * \~english @brief Program the channel and start it.
     *           x has passed the checks of the class (dir, flags, len and alignment; the burst of a peripheral transfer is one of
     *           `bursts` within `burst_bytes`); wl = log2(x->width), 0..3. KW_OK or an error of kw_dma_start(); after an error
     *           the hardware of the channel is idle, stays idle, and nothing of the driver's memory is taken. Its first statement
     *           asks KW_DMA_ISSUE(): nobody but the class core may call it.
     * \~korean  @brief 채널을 설정하고 시작한다.
     *           x는 클래스의 dir, flags, len, 정렬 검사를 통과했다. 주변 장치 전송의 버스트는 `burst_bytes` 이내인 `bursts` 값 중
     *           하나다. wl = log2(x->width)로 범위는 0..3이다. KW_OK 또는 kw_dma_start()의 오류를 반환한다. 오류가 나면 채널
     *           하드웨어는 유휴 상태를 유지하고 드라이버 메모리를 점유하지 않는다. 첫 문장에서 KW_DMA_ISSUE()를 검사한다. 클래스
     *           코어만 이 함수를 호출할 수 있다.
     */
    int (*start)(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl);
    /**
     * \~english @brief stop and left: their first statement asks KW_DMA_SLOT().
     *           Abort the channel, wait (bounded) until the hardware confirms, clear its interrupt causes, free its descriptors.
     *           KW_OK: stopped, *left = bytes not written to the destination (0 when the transfer had finished). KW_EIO: stopped,
     *           and an error of the transfer was pending in the hardware. KW_ETIMEOUT: not confirmed, nothing is freed.
     * \~korean  @brief stop과 left는 첫 문장에서 KW_DMA_SLOT()을 검사한다.
     *           채널을 중단하고 제한 시간 안에 하드웨어가 확인할 때까지 기다린 뒤 인터럽트 원인을 지우고 디스크립터를 해제한다.
     *           KW_OK면 멈췄고 *left에는 목적지에 쓰지 못한 바이트 수(이미 완료됐다면 0)가 들어간다. KW_EIO면 멈췄고 하드웨어에
     *           처리하지 않은 전송 오류가 있었다. KW_ETIMEOUT이면 정지를 확인하지 못했으며 아무것도 해제하지 않는다.
     */
    int (*stop)(const struct kw_device *dev, uint32_t chan, uint32_t *left);
    /**
     * \~english @brief Bytes not yet written to the destination, for kw_dma_status(): a snapshot of a running transfer.
     * \~korean  @brief kw_dma_status()에 쓸 값.
     *           전송 중 한 시점에 목적지에 아직 쓰지 않은 바이트 수다.
     */
    uint32_t (*left)(const struct kw_device *dev, uint32_t chan);
};

/**
 * \~english @brief Report from the driver's interrupt handler, lock held, for a channel whose state is KW_DMA_CH_BUSY: the
 *           transfer has ended (status KW_OK or KW_EIO), or a ring has finished a round (KW_OK).
 *           Sets the slot idle (a ring with KW_OK stays busy), stores the result, calls done().
 * \~korean  @brief 드라이버의 인터럽트 핸들러가 락을 잡은 채 KW_DMA_CH_BUSY 채널의 전송이 끝났거나(status는 KW_OK 또는 KW_EIO)
 *           링이 한 바퀴 돌았음(KW_OK)을 알린다.
 *           slot을 유휴 상태로 바꾸고(KW_OK인 링은 계속 사용 중) 결과를 저장한 뒤 done()을 호출한다.
 */
void kw_dma_complete(struct kw_dma_ctlr *c, uint32_t chan, int status);

/**
 * \~english @brief What the interrupt handler of a driver returns, lock held.
 *           n: 1 if this run has ended a transfer, reported a round of a ring or removed a fault, else 0. A run without work
 *           returns 1, once, when a stop or a poll has done the work: an interrupt that the interrupt controller has latched
 *           still brings the handler, and the driver core masks a line whose handler says 0 too often in a row.
 * \~korean  @brief 드라이버의 인터럽트 핸들러가 락을 잡은 채 반환할 값.
 *           이번에 전송을 끝냈거나 링 한 바퀴를 보고했거나 폴트를 해소했으면 n은 1, 아니면 0이다. 정지나 폴링으로 이미 처리해 할
 *           일이 없다면 한 번만 1을 반환한다. 인터럽트 컨트롤러에 래치된 인터럽트는 그래도 핸들러를 호출하고 핸들러가 연속으로
 *           너무 자주 0을 반환하면 드라이버 코어가 해당 선을 마스킹하기 때문이다.
 */
static inline int kw_dma_handled(struct kw_dma_ctlr *c, int n)
{
    if (n == 0 && (c->marks & KW_DMA_M_LATE) != 0u) {
        c->marks = (uint8_t)(c->marks & ~KW_DMA_M_LATE);
        n = 1;
    }
    return n;
}

/**
 * \~english @brief 1 if a channel of the controller is busy or lost, else 0 (for suspend).
 *           Lock held.
 * \~korean  @brief 컨트롤러에 사용 중이거나 잃어버린 채널이 있으면 1, 없으면 0이다(suspend용).
 *           락을 잡고 호출한다.
 */
int kw_dma_busy(const struct kw_dma_ctlr *c);

/**
 * \~english @brief The four ID bytes of an Arm PrimeCell at addr, addr + 4, + 8, + 12 (PeriphID0..3 at 0xFE0), byte 0 in bits
 *           7:0.
 *           Boot or thread.
 * \~korean  @brief addr, addr + 4, + 8, + 12에 있는 Arm PrimeCell의 ID 4바이트(0xFE0의 PeriphID0..3).
 *           바이트 0이 비트 7:0에 온다. 부팅 중이나 스레드에서 호출한다.
 */
uint32_t kw_dma_id4(uintptr_t addr);

/**
 * \~english @brief The register blocks that are closed to DMA.
 *           A transfer into a register of an eMMC host or of an SPI controller with a flash sends commands to that memory past
 *           every check of kw/guard.h, and one into a register of a DMA controller programs such a transfer. kw_dma_start()
 *           refuses them, but struct kw_dma_ops is public: whoever has dev->api can jump past it. So each driver asks once more,
 *           against copies of the list that kw_dma_start() does not use. With any == 0 (no such block in the image) all of it
 *           costs nothing. A loadable driver has no check: the generator refuses it in an image with a closed block.
 *
 *           KW_DMA_ISSUE(any, dev, chan, x, wl, lo, hi): the FIRST statement of start(), before a register, a list item or a byte
 *           of a program is written; dev, chan, x and wl are its arguments.
 *             any     <DRV>_ANY_CLOSED of kw/dtcfg/<drv>.h
 *             lo, hi  <DRV>_CLOSED_LO, <DRV>_CLOSED_HI
 *           KW_OK; KW_EGUARD: the call did not come through kw_dma_start(), or a byte that the transfer would read or write is
 *           closed: a trip (kw/guard.h). The driver returns it and has touched nothing. Lock held.
 *
 *           KW_DMA_REISSUE(any, dev, chan, y, wl, lo, hi): before a handler starts the next command, or the next round, of a
 *           transfer that runs. y: src and dst as the hardware or the program holds them NOW, len: the bytes of the piece, dir
 *           and flags of the transfer. KW_EGUARD: as above; the driver stops the channel and reports KW_EIO with
 *           kw_dma_complete(). Lock held.
 *
 *           KW_DMA_SLOT(any, dev, chan, slots): the FIRST statement of stop() and left(), which have an address as well: that of
 *           the registers of the channel. For a number that the class core never gives they are those of another device, and a
 *           stop writes.
 *           slots  a constant: the channels for which the driver has data. Not nchan, which is RAM. KW_OK; KW_EGUARD: no such
 *                  channel, so somebody has called past the class: a trip. The driver has touched nothing. Lock held.
 *
 *           KW_DMA_LIFE(any, dev, what): the first question of probe() and resume(), with KW_DMA_LIFE_START, and of suspend() and
 *           remove(), with KW_DMA_LIFE_STOP. Is it the driver core that calls? Somebody who has found the function in dev->drv
 *           would stop the channels in the middle of the data of a flash. KW_OK; KW_EGUARD: this device is not being started, or
 *           stopped, now: a trip. The driver has touched nothing, no clock either. Any context.
 * \~korean  @brief DMA 접근을 막은 레지스터 블록.
 *           eMMC 호스트나 플래시가 달린 SPI 컨트롤러의 레지스터로 전송하면 kw/guard.h의 모든 검사를 건너뛰고 해당 메모리에 명령을
 *           보낸다. DMA 컨트롤러의 레지스터로 전송하면 그런 전송을 설정할 수도 있다. kw_dma_start()는 이를 거부하지만 struct
 *           kw_dma_ops가 공개되어 있어 dev->api만 있으면 이 함수를 건너뛸 수 있다. 그래서 각 드라이버가 kw_dma_start()에서 쓰지
 *           않는 별도 목록 사본으로 한 번 더 검사한다. any == 0이면(이미지에 차단 블록이 없으면) 이 검사에 비용이 들지 않는다.
 *           적재형 드라이버에는 이 검사가 없으며 생성기가 차단 블록이 있는 이미지에 그런 드라이버를 허용하지 않는다.
 *           KW_DMA_ISSUE(any, dev, chan, x, wl, lo, hi)는 start()의 첫 문장으로, 레지스터나 목록 항목 또는 프로그램 한 바이트라도
 *           쓰기 전에 실행한다. dev, chan, x, wl은 start()의 인자다. any는 kw/dtcfg/<drv>.h의 <DRV>_ANY_CLOSED이며 lo, hi는
 *           <DRV>_CLOSED_LO, <DRV>_CLOSED_HI다. 정상이면 KW_OK다. kw_dma_start()를 거치지 않았거나 읽거나 쓸 바이트 중 하나라도
 *           차단돼 있으면 보호 장치(kw/guard.h)가 발동해 KW_EGUARD가 된다. 드라이버는 아무것도 건드리지 않고 이 값을 반환한다.
 *           락을 잡고 호출한다. KW_DMA_REISSUE(any, dev, chan, y, wl, lo, hi)는 핸들러가 진행 중인 전송의 다음 명령이나 다음
 *           바퀴를 시작하기 전에 쓴다. y에는 현재 하드웨어나 프로그램이 가진 src와 dst, 이번 조각의 바이트 수 len, 전송의 dir과
 *           flags를 넣는다. KW_EGUARD의 뜻은 위와 같다. 드라이버는 채널을 멈추고 kw_dma_complete()로 KW_EIO를 알린다. 락을 잡고
 *           호출한다. KW_DMA_SLOT(any, dev, chan, slots)는 stop()과 left()의 첫 문장이다. 두 함수도 채널 레지스터의 주소를
 *           사용한다. 클래스 코어가 절대 주지 않는 번호라면 다른 장치의 레지스터가 되고 stop은 거기에 쓰기까지 한다. slots는
 *           드라이버가 데이터를 가진 채널 수를 나타내는 상수다. RAM에 있는 nchan을 쓰지 않는다. 정상은 KW_OK다. KW_EGUARD면
 *           존재하지 않는 채널로, 누군가 클래스를 건너뛰고 호출해 보호 장치가 발동했다. 드라이버는 아무것도 건드리지 않았다. 락을
 *           잡고 호출한다. KW_DMA_LIFE(any, dev, what)는 probe()와 resume()이 KW_DMA_LIFE_START로, suspend()와 remove()가
 *           KW_DMA_LIFE_STOP으로 가장 먼저 검사한다. 드라이버 코어가 호출했는지 확인한다. 누군가 dev->drv에서 함수를 찾아
 *           호출하면 플래시 데이터를 전송하다 채널을 멈출 수 있기 때문이다. 정상은 KW_OK다. KW_EGUARD면 현재 이 장치를 시작하거나
 *           정지하는 중이 아니어서 보호 장치가 발동했다. 드라이버는 클록을 비롯해 아무것도 건드리지 않았다. 어느 문맥에서나
 *           호출할 수 있다.
 */
#define KW_DMA_LIFE_START   0x102u
#define KW_DMA_LIFE_STOP    0x103u
#ifdef KW_MODULE_BUILD
#define KW_DMA_ISSUE(any, dev, chan, x, wl, lo, hi)     ((void)(chan), (void)(wl), KW_OK)
#define KW_DMA_REISSUE(any, dev, chan, y, wl, lo, hi)   ((void)(y), KW_OK)
#define KW_DMA_SLOT(any, dev, chan, slots)              ((void)(chan), KW_OK)
#define KW_DMA_LIFE(any, dev, what)                     KW_OK
#else
#define KW_DMA_ISSUE(any, dev, chan, x, wl, lo, hi)     KW_DMA_ISSUE_(any, dev, chan, x, wl, lo, hi)
#define KW_DMA_ISSUE_(any, dev, chan, x, wl, lo, hi)    KW_DMA_ISSUE_##any(dev, chan, x, wl, lo, hi)
#define KW_DMA_ISSUE_0(dev, chan, x, wl, lo, hi)        ((void)(chan), (void)(wl), KW_OK)
#define KW_DMA_ISSUE_1(dev, chan, x, wl, lo, hi)        kw_dma_issue(dev, chan, x, wl, lo, hi)
#define KW_DMA_REISSUE(any, dev, chan, y, wl, lo, hi)   KW_DMA_REISSUE_(any, dev, chan, y, wl, lo, hi)
#define KW_DMA_REISSUE_(any, dev, chan, y, wl, lo, hi)  KW_DMA_REISSUE_##any(dev, chan, y, wl, lo, hi)
#define KW_DMA_REISSUE_0(dev, chan, y, wl, lo, hi)      ((void)(y), KW_OK)
#define KW_DMA_REISSUE_1(dev, chan, y, wl, lo, hi)      kw_dma_reissue(dev, chan, y, wl, lo, hi)
#define KW_DMA_SLOT(any, dev, chan, slots)              KW_DMA_SLOT_(any, dev, chan, slots)
#define KW_DMA_SLOT_(any, dev, chan, slots)             KW_DMA_SLOT_##any(dev, chan, slots)
#define KW_DMA_SLOT_0(dev, chan, slots)                 ((void)(chan), KW_OK)
#define KW_DMA_SLOT_1(dev, chan, slots)                 ((chan) < (slots) ? KW_OK : kw_dma_no_slot(dev, chan))
#define KW_DMA_LIFE(any, dev, what)                     KW_DMA_LIFE_(any, dev, what)
#define KW_DMA_LIFE_(any, dev, what)                    KW_DMA_LIFE_##any(dev, what)
#define KW_DMA_LIFE_0(dev, what)                        KW_OK
#define KW_DMA_LIFE_1(dev, what)                        kw_dma_life(dev, what)
/**
 * \~english @brief Private: the cold half of the first two, and the others.
 *           how: wl, and KW_DMA_AGAIN for a transfer that runs.
 * \~korean  @brief 내부용.
 *           앞 두 검사의 드물게 실행되는 부분과 나머지 검사다. how에는 wl을 넣고 전송 중이면 KW_DMA_AGAIN도 넣는다.
 */
#define KW_DMA_AGAIN        0x100u
int kw_dma_issue_cold(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t how);
int kw_dma_no_slot(const struct kw_device *dev, uint32_t chan);
int kw_dma_life(const struct kw_device *dev, uint32_t what);
/**
 * \~english @brief A start of the data phase of a flash.
 *           In kw_dma_chan.flags only, never in kw_dma_xfer.flags; it opens nothing by itself.
 * \~korean  @brief 플래시 데이터 단계의 시작.
 *           kw_dma_chan.flags에만 쓰고 kw_dma_xfer.flags에는 쓰지 않는다. 이 값만으로는 접근을 허용하지 않는다.
 */
#define KW_DMA_F_OWNER      0x80u
#define KW_DMA_PASS_OWNER   0x8000u         /**<
     * \~english @brief the same in kw_dma_ctlr.pass
     * \~korean  @brief kw_dma_ctlr.pass에서 같은 뜻으로 쓰는 값
     */
/**
 * \~english @brief The open pass names the transfer and the channel.
 *           Bit 0 is set: it is never 0.
 * \~korean  @brief 유효한 통행 허가 값은 전송과 채널을 지정한다.
 *           비트 0이 켜져 있어 값이 절대 0이 되지 않는다.
 */
static inline uint32_t kw_dma_pass_open(const struct kw_dma_xfer *x, uint32_t chan)
{
    return (((uint32_t)(uintptr_t)x >> 2 ^ chan << 10) & 0x7FFEu) | 1u;
}
/**
 * \~english @brief 0: no byte of [at, at + len) lies from lo to hi, also when the range goes around the end of the address space.
 *           An address that does not advance is asked with len, too: 1 only means that the cold half has to look.
 * \~korean  @brief 0이면 [at, at + len)의 어느 바이트도 lo부터 hi까지의 범위에 들지 않는다.
 *           주소 공간의 끝을 넘어 처음으로 돌아가도 같다. 고정 주소도 len으로 검사하므로 1은 드물게 실행되는 쪽에서 더 확인해야
 *           한다는 뜻일 뿐이다.
 */
static inline int kw_dma_near(uint32_t at, uint32_t len, uint32_t lo, uint32_t hi)
{
    return at - lo <= hi - lo || lo - at < len;
}
static inline __attribute__((always_inline))
int kw_dma_issue(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *x, uint32_t wl, uint32_t lo, uint32_t hi)
{
    struct kw_dma_ctlr *c = dev->data;

    if (c->pass != kw_dma_pass_open(x, chan) || kw_dma_near(x->src, x->len, lo, hi) || kw_dma_near(x->dst, x->len, lo, hi))
        return kw_dma_issue_cold(dev, chan, x, wl);
    c->pass = 0u;                           /**<
         * \~english @brief for one start
         * \~korean  @brief 시작 한 번에 한해 사용
         */
    return KW_OK;
}
static inline __attribute__((always_inline))
int kw_dma_reissue(const struct kw_device *dev, uint32_t chan, const struct kw_dma_xfer *y, uint32_t wl, uint32_t lo, uint32_t hi)
{
    return kw_dma_near(y->src, y->len, lo, hi) || kw_dma_near(y->dst, y->len, lo, hi) ? kw_dma_issue_cold(dev, chan, y, wl | KW_DMA_AGAIN) : KW_OK;
}
#endif

#if KW_CFG_DRIVER_MODULES
/**
 * \~english @brief Register the driver of a DMA controller that lives in a module.
 *           It is kw_driver_register() under a name of its own, so that its export key covers struct kw_driver, struct kw_dma_ops
 *           and struct kw_dma_ctlr and a module built for another layout is refused when it is loaded.
 *             drv     the driver object of the module; its api points to a struct kw_dma_ops, and the data of its devices begins
 *                     with a struct kw_dma_ctlr.
 *           compat  the compatible id the driver binds to, as for kw_driver_register(). Returns what kw_driver_register() returns
 *                   (kw/device.h). Context: the init function of a module.
 * \~korean  @brief 모듈 안의 DMA 컨트롤러 드라이버를 등록한다.
 *           kw_driver_register()에 별도 이름을 붙여 내보내기 키에 struct kw_driver, struct kw_dma_ops, struct kw_dma_ctlr가
 *           포함되게 한다. 따라서 다른 레이아웃으로 빌드한 모듈은 적재 시 거부된다. drv는 모듈의 드라이버 객체다. api는 struct
 *           kw_dma_ops를 가리키며 장치 데이터는 struct kw_dma_ctlr로 시작한다. compat는 kw_driver_register()에서처럼 드라이버가
 *           연결될 compatible ID다. kw_driver_register()의 반환값을 그대로 돌려준다(kw/device.h). 모듈의 init 함수에서 호출한다.
 */
int kw_dma_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/**
 * \~english @brief For the unload of a module, called by kw_dev_cb_purge(): every channel whose callback or argument lies in the
 *           block [lo, hi) of the module is stopped and released, with the reference that kw_dma_request() took.
 *           Returns their number, those included whose hardware did not stop: they are still claimed, and the caller asks again.
 *           Context: thread.
 * \~korean  @brief 모듈을 내릴 때 kw_dev_cb_purge()가 호출한다.
 *           콜백이나 인자가 모듈의 [lo, hi) 블록에 속하는 채널을 모두 정지하고 kw_dma_request()로 얻은 참조와 함께 반납한다. 대상
 *           채널 수를 반환한다. 하드웨어가 멈추지 않은 채널도 그 수에 넣는다. 그런 채널은 여전히 확보된 상태라 호출자가 다시
 *           요청한다. 스레드에서 호출한다.
 */
uint32_t kw_dma_purge(uintptr_t lo, uintptr_t hi);
#endif

#endif /* KW_DRIVERS_DMA_H / KW_DRIVERS_DMA_H 헤더 가드 */
