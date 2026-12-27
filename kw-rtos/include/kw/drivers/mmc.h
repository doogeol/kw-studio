/**
 * @file
 * \~english @brief Class "mmc" (KW_CLASS_MMC): eMMC host controllers.
 *           The contract between a controller driver (drivers/mmc) and the eMMC subsystem (subsys/emmc), which owns the protocol,
 *           the lock and every wait for the device.
 *
 *           Who uses what: a user of the storage calls kw_part_*() or kw_emmc_*() (kw/emmc.h) and nothing of this header, which
 *           declares no function. NOBODY BUT THE SUBSYSTEM SENDS A COMMAND: one that is made by hand would pass by every check of
 *           kw/guard.h. The status, the registers and the facts of a device are calls of kw/emmc.h. An operation of struct
 *           kw_mmc_ops that is called through dev->api answers KW_EGUARD, sends nothing, and counts as a trip: no storage is
 *           written until the next reset. So does a function of its life cycle that somebody else than the driver core calls
 *           through dev->drv.
 *
 *           A host driver embeds struct kw_mmc_host as the first member of its data and fills in struct kw_mmc_ops. What it calls
 *           is in drivers/mmc/mmc_owner.h: kw_mmc_life() first in probe() and resume(), then kw_mmc_host_init() in probe(),
 *           kw_emmc_attach() last in both, kw_emmc_detach() in suspend() and remove(), and kw_mmc_pass() at the start of
 *           request(), set_ios() and hw_reset(). It is a part of the firmware: a loadable module cannot be a host driver (the
 *           devicetree generator refuses it), and every node of this class, whatever its state, is taken to have an eMMC behind
 *           it.
 *
 *           A host sends one command per request and nothing on its own: no stop command, no block count, no retry, no wait for
 *           the end of the busy phase. All of that is the same for every controller and lives in the subsystem.
 *
 *           "Thread" is a thread that may block (kw_drv_can_block() is 1) and holds no spinlock. Nothing here runs in an
 *           interrupt handler, with interrupts masked or before the scheduler. In probe() and resume() the interrupt line of the
 *           device is off: kw_drv_wait() polls then and runs the handler on the stack of the caller.
 * \~korean  @brief eMMC 호스트 컨트롤러 클래스 "mmc"(KW_CLASS_MMC).
 *           컨트롤러 드라이버(drivers/mmc)와 eMMC 서브시스템(subsys/emmc) 사이의 규약이다. 프로토콜, 락, 장치를 기다리는 일은
 *           모두 서브시스템이 맡는다. 저장 장치 사용자는 kw_part_*()나 kw_emmc_*()(kw/emmc.h)를 호출한다. 이 헤더에는 함수 선언이
 *           없으며 사용자가 직접 쓸 것도 없다. 명령은 반드시 서브시스템만 보낸다. 명령을 직접 만들면 kw/guard.h의 모든 검사를
 *           건너뛰게 된다. 장치의 상태, 레지스터, 사양은 kw/emmc.h의 함수로 확인한다. dev->api로 struct kw_mmc_ops의 연산을 직접
 *           호출하면 아무것도 보내지 않고 KW_EGUARD를 반환한다. 보호 장치가 발동하므로 다음 리셋까지 저장 장치에 쓸 수 없다.
 *           드라이버 코어 이외의 코드가 dev->drv로 장치 수명 주기 함수를 호출해도 같다. 호스트 드라이버는 데이터의 첫 멤버에
 *           struct kw_mmc_host를 넣고 struct kw_mmc_ops를 채운다. 호출할 함수는 drivers/mmc/mmc_owner.h에 있다. probe()와
 *           resume()은 kw_mmc_life()를 먼저 호출하고 probe()는 이어서 kw_mmc_host_init()을 호출한다. 둘 다 마지막에
 *           kw_emmc_attach()를 호출한다. suspend()와 remove()에서는 kw_emmc_detach()를, request(), set_ios(), hw_reset() 시작
 *           부분에서는 kw_mmc_pass()를 호출한다. 호스트 드라이버는 펌웨어의 일부다. 적재형 모듈은 devicetree 생성기가 호스트
 *           드라이버로 허용하지 않는다. 이 클래스의 모든 노드에는 상태와 관계없이 eMMC가 연결돼 있다고 본다. 호스트는 요청당 명령
 *           하나만 보낸다. 정지 명령, 블록 수 지정, 재시도, busy 종료 대기는 직접 하지 않는다. 이 동작은 모든 컨트롤러에서 같아
 *           서브시스템이 처리한다. 여기서 "스레드"는 블록할 수 있고(kw_drv_can_block()이 1) 스핀락을 잡지 않은 스레드다. 인터럽트
 *           핸들러 안이나 인터럽트를 마스킹한 상태, 스케줄러 시작 전에는 여기 있는 어떤 동작도 실행하지 않는다. probe()와
 *           resume()에서는 장치의 인터럽트 선이 꺼져 있으므로 kw_drv_wait()가 폴링하며 호출자의 스택에서 핸들러를 실행한다.
 */
#ifndef KW_DRIVERS_MMC_H
#define KW_DRIVERS_MMC_H

#include <stddef.h>
#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/span.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KW_MMC_BLOCK 512u               /**<
     * \~english @brief bytes per block of every data phase
     * \~korean  @brief 모든 데이터 단계에 적용할 블록당 바이트 수
     */

/**
 * \~english @brief kw_mmc_req.flags, bits 4:0: the response.
 * \~korean  @brief kw_mmc_req.flags의 비트 4:0은 응답을 지정한다.
 */
#define KW_MMC_RSP_PRESENT 0x01u        /**<
     * \~english @brief a response is expected
     * \~korean  @brief 응답을 기다린다.
     */
#define KW_MMC_RSP_136     0x02u        /**<
     * \~english @brief 136 bits (R2)
     * \~korean  @brief 136비트(R2)
     */
#define KW_MMC_RSP_CRC     0x04u        /**<
     * \~english @brief check its CRC7
     * \~korean  @brief 응답의 CRC7을 검사한다.
     */
#define KW_MMC_RSP_BUSY    0x08u        /**<
     * \~english @brief the device may hold DAT0 low afterwards.
     *           A host does NOT wait for the end of busy: the caller polls card_busy()
     * \~korean  @brief 이후 장치가 DAT0을 low로 유지할 수 있다.
     *           호스트는 busy 해제를 기다리지 않는다. 호출자가 card_busy()를 폴링한다.
     */
#define KW_MMC_RSP_OPCODE  0x10u        /**<
     * \~english @brief check the command index in the response
     * \~korean  @brief 응답의 명령 인덱스를 검사한다.
     */
/**
 * \~english @brief The responses of the eMMC commands.
 * \~korean  @brief eMMC 명령별 응답
 */
#define KW_MMC_RSP_NONE    0u
#define KW_MMC_RSP_R1      (KW_MMC_RSP_PRESENT | KW_MMC_RSP_CRC | KW_MMC_RSP_OPCODE)
#define KW_MMC_RSP_R1B     (KW_MMC_RSP_R1 | KW_MMC_RSP_BUSY)
#define KW_MMC_RSP_R2      (KW_MMC_RSP_PRESENT | KW_MMC_RSP_136 | KW_MMC_RSP_CRC)
#define KW_MMC_RSP_R3      KW_MMC_RSP_PRESENT
/**
 * \~english @brief kw_mmc_req.flags, bits 7:5.
 * \~korean  @brief kw_mmc_req.flags의 비트 7:5
 */
#define KW_MMC_DATA_READ   0x20u        /**<
     * \~english @brief data phase device -> host, req->blocks blocks into req->buf
     * \~korean  @brief 데이터 단계에서 장치에서 호스트로 req->blocks개 블록을 읽어 req->buf에 넣는다.
     */
#define KW_MMC_DATA_WRITE  0x40u        /**<
     * \~english @brief data phase host -> device, req->blocks blocks from req->buf
     * \~korean  @brief 데이터 단계에서 호스트의 req->buf에서 장치로 req->blocks개 블록을 보낸다.
     */
#define KW_MMC_F_INIT      0x80u        /**<
     * \~english @brief send 80 clocks before the command (first CMD0 after power-on)
     * \~korean  @brief 명령을 보내기 전에 클록 80개를 보낸다(전원을 켠 뒤 첫 CMD0).
     */

/**
 * \~english @brief kw_mmc_req.err: what went wrong, set by the host together with a result other than KW_OK.
 * \~korean  @brief kw_mmc_req.err는 오류 원인이다.
 *           호스트가 KW_OK 이외의 결과와 함께 설정한다.
 */
#define KW_MMC_ERR_RSP_TIMEOUT  0x01u   /**<
     * \~english @brief no response within 64 clocks
     * \~korean  @brief 64클록 안에 응답이 없음
     */
#define KW_MMC_ERR_RSP_CRC      0x02u   /**<
     * \~english @brief response CRC
     * \~korean  @brief 응답 CRC 오류
     */
#define KW_MMC_ERR_RSP_BAD      0x04u   /**<
     * \~english @brief response end bit, index mismatch, malformed
     * \~korean  @brief 응답 종료 비트 오류, 인덱스 불일치 또는 형식 오류
     */
#define KW_MMC_ERR_DATA_TIMEOUT 0x08u   /**<
     * \~english @brief data did not start or stalled (hardware time-out)
     * \~korean  @brief 데이터 전송 미시작 또는 중간에 멈춤(하드웨어 시간 초과)
     */
#define KW_MMC_ERR_DATA_CRC     0x10u   /**<
     * \~english @brief read data CRC; write: negative or missing CRC status
     * \~korean  @brief 읽기는 데이터 CRC 오류, 쓰기는 CRC 상태가 부정 응답이거나 누락됨
     */
#define KW_MMC_ERR_DATA_END     0x20u   /**<
     * \~english @brief start bit or end bit of a data block
     * \~korean  @brief 데이터 블록의 시작 비트 또는 종료 비트 오류
     */
#define KW_MMC_ERR_FIFO         0x40u   /**<
     * \~english @brief FIFO overrun / underrun, DMA bus or descriptor error
     * \~korean  @brief FIFO 오버런 / 언더런, DMA 버스 또는 디스크립터 오류
     */
#define KW_MMC_ERR_HOST         0x80u   /**<
     * \~english @brief the controller did not take or finish the command in the software limit (start bit stuck, inhibit stuck,
     *           no interrupt)
     * \~korean  @brief 소프트웨어 제한 시간 내에 컨트롤러가 명령을 받지 않거나 끝내지 못함(시작 비트나 inhibit 상태 고정,
     *           인터럽트 없음)
     */

/**
 * \~english @brief One command with its optional data phase.
 *           The caller fills arg, buf, blocks, timeout_ms, opcode and flags; the host fills resp and err. Storage of the caller;
 *           not kept after the call.
 * \~korean  @brief 명령 한 건과 선택적 데이터 단계.
 *           호출자가 arg, buf, blocks, timeout_ms, opcode, flags를 채우고 호스트가 resp와 err를 채운다. 저장 공간은 호출자
 *           소유이며 호출 뒤 보관하지 않는다.
 */
struct kw_mmc_req {                     /**<
     * \~english @brief 32 bytes (pointers of 4 bytes)
     * \~korean  @brief 32바이트(포인터는 4바이트)
     */
    uint32_t arg;                       /**<
         * \~english @brief command argument
         * \~korean  @brief 명령 인자
         */
    uint32_t resp[4];                   /**<
         * \~english @brief 48-bit response: resp[0] = its 32 payload bits (device status, OCR).
         *           136-bit response: resp[3] = bits 127:96 ... resp[0] = bits 31:0 of the CID / CSD register, bit numbers as in
         *           JEDEC; bits 7:0 (CRC7, end bit) are undefined. Valid after KW_OK. After any other result resp[0] is 0, or the
         *           48-bit response if one arrived intact before the data phase failed (the device's reason is in it)
         * \~korean  @brief 48비트 응답이면 resp[0]에 페이로드 32비트(장치 상태, OCR)가 들어간다.
         *           136비트 응답이면 CID / CSD 레지스터의 비트 127:96은 resp[3]에, 마지막 비트 31:0은 resp[0]에 들어간다. 비트
         *           번호는 JEDEC을 따르며 비트 7:0(CRC7, 종료 비트)은 정의되지 않는다. KW_OK 뒤에만 유효하다. 다른 결과이면
         *           resp[0]은 0이다. 단, 데이터 단계 실패 전에 48비트 응답이 온전히 도착했으면 장치가 알린 원인이 담긴 그 응답이
         *           들어간다.
         */
    void    *buf;                       /**<
         * \~english @brief blocks x 512 bytes at ANY alignment; not modified by a write.
         *           Ignored without a data flag
         * \~korean  @brief 정렬 제한 없이 blocks x 512바이트.
         *           쓰기 때는 바뀌지 않는다. 데이터 플래그가 없으면 무시한다.
         */
    uint16_t blocks;                    /**<
         * \~english @brief 1 ..
         *           host->max_blocks with a data flag
         * \~korean  @brief 데이터 플래그가 있을 때 1 ..
         *           host->max_blocks
         */
    uint16_t timeout_ms;                /**<
         * \~english @brief software limit of the data phase, 1 ..
         *           65535 ms; without data phase unused (the host allows 10 ms for the response)
         * \~korean  @brief 데이터 단계의 소프트웨어 제한 시간은 1 ..
         *           65535 ms다. 데이터 단계가 없으면 쓰지 않는다(호스트는 응답을 10 ms까지 기다린다).
         */
    uint8_t  opcode;                    /**<
         * \~english @brief command index 0 ..
         *           63
         * \~korean  @brief 명령 인덱스 0 ..
         *           63
         */
    uint8_t  flags;                     /**<
         * \~english @brief KW_MMC_RSP_* | KW_MMC_DATA_* | KW_MMC_F_INIT
         * \~korean  @brief KW_MMC_RSP_* | KW_MMC_DATA_* | KW_MMC_F_INIT 조합
         */
    uint8_t  err;                       /**<
         * \~english @brief KW_MMC_ERR_*; 0 after KW_OK
         * \~korean  @brief KW_MMC_ERR_* 코드.
         *           KW_OK 뒤에는 0
         */
    uint8_t  reserved;                  /**<
         * \~english @brief 0
         * \~korean  @brief 값은 0
         */
};

/**
 * \~english @brief Values of kw_mmc_ios.timing and .power.
 * \~korean  @brief kw_mmc_ios.timing과 .power 값
 */
#define KW_MMC_TIMING_LEGACY 0u         /**<
     * \~english @brief up to 26 MHz, backward-compatible timing
     * \~korean  @brief 최대 26 MHz, 하위 호환 타이밍
     */
#define KW_MMC_TIMING_HS     1u         /**<
     * \~english @brief high speed SDR, up to 52 MHz
     * \~korean  @brief 고속 SDR, 최대 52 MHz
     */
#define KW_MMC_POWER_OFF     0u         /**<
     * \~english @brief bus power off (a host without power control stops the clock)
     * \~korean  @brief 버스 전원 끔(전원 제어가 없는 호스트는 클록을 멈춘다)
     */
#define KW_MMC_POWER_ON      1u

/**
 * \~english @brief Bus conditions, for set_ios: 8 bytes.
 * \~korean  @brief set_ios에 전달할 버스 조건.
 *           8바이트다.
 */
struct kw_mmc_ios {
    uint32_t clock_hz;                  /**<
         * \~english @brief the card clock must not exceed this; 0 = clock stopped
         * \~korean  @brief 카드 클록의 상한.
         *           0이면 클록 정지
         */
    uint8_t  bus_width;                 /**<
         * \~english @brief 1, 4 or 8 data lines
         * \~korean  @brief 데이터 선 1, 4 또는 8개
         */
    uint8_t  timing;                    /**<
         * \~english @brief KW_MMC_TIMING_*
         * \~korean  @brief KW_MMC_TIMING_* 타이밍
         */
    uint8_t  power;                     /**<
         * \~english @brief KW_MMC_POWER_*
         * \~korean  @brief KW_MMC_POWER_* 전원 상태
         */
    uint8_t  reserved;                  /**<
         * \~english @brief 0
         * \~korean  @brief 값은 0
         */
};

/**
 * \~english @brief Table of a host controller driver.
 *           The subsystem calls every operation with the lock of the host held, through the door of drivers/mmc/mmc_owner.h, so a
 *           driver needs no lock for its own state but the spinlock that it shares with its handler. All but card_busy() ask
 *           kw_mmc_pass() behind their argument check and return its KW_EGUARD without having touched a register. The mandatory
 *           operations come first ("mandatory-ops": 3 in classes.json); new ones are appended.
 * \~korean  @brief 호스트 컨트롤러 드라이버의 연산 표.
 *           서브시스템은 호스트 락을 잡고 drivers/mmc/mmc_owner.h의 진입점을 거쳐 모든 연산을 호출한다. 드라이버 자체 상태는
 *           핸들러와 공유하는 스핀락만으로 보호할 수 있다. card_busy()를 제외한 모든 연산은 인자 검사 뒤 kw_mmc_pass()를 확인하고
 *           KW_EGUARD가 나오면 레지스터를 건드리지 않고 그대로 반환한다. 필수 연산을 앞에 둔다(classes.json의 "mandatory-ops"는
 *           3). 새 연산은 뒤에 붙인다.
 */
struct kw_mmc_ops {
    /**
     * \~english @brief Send one command, move its data, return when the response (and the data phase) ended.
     *           Does not wait for busy, sends no other command (no stop, no CMD23) and does not retry. After any result but KW_OK
     *           and KW_ENODEV the controller is idle again and clean (FIFO / lines reset, causes cleared), and has said so: its
     *           reset bits read 0 from a controller that still answers. The DEVICE may still be in a data state: the caller
     *           recovers it. A command with opcode 12 or 13 is issued even while the previous data transfer has not ended. KW_OK;
     *           KW_ETIMEOUT: no response (err RSP_TIMEOUT), the data phase timed out (DATA_TIMEOUT) or the software limit passed
     *           (HOST); KW_EIO: any other KW_MMC_ERR_*; KW_EINVAL: blocks 0 or above host->max_blocks with a data flag, both data
     *           flags; KW_EGUARD: the caller did not come through the door of the subsystem, or the descriptors for the internal
     *           DMA did not match the buffer, a trip (kw/guard.h): nothing was sent (err HOST), and it is not tried again;
     *           KW_ENODEV: the internal DMA did not confirm its stop, in this request or an earlier one. The controller is
     *           switched off until the system is reset; nothing more is sent (err HOST). The buffer is the caller's. Never
     *           KW_EISR: the lock has already refused a caller that may not block. Thread; with the interrupt line off (probe,
     *           resume) it polls.
     * \~korean  @brief 명령 하나를 보내 데이터를 옮기고 응답과 데이터 단계가 끝나면 반환한다.
     *           busy 해제를 기다리지 않고 정지 명령이나 CMD23 등 다른 명령도 보내지 않으며 재시도도 하지 않는다. KW_OK와
     *           KW_ENODEV 외의 결과라면 컨트롤러는 다시 깨끗한 유휴 상태다. FIFO와 선을 리셋하고 원인을 지웠으며 여전히 응답하는
     *           컨트롤러에서 리셋 비트가 0임을 확인했다. 장치는 아직 데이터 상태일 수 있으므로 호출자가 복구한다. opcode 12나
     *           13의 명령은 이전 데이터 전송이 끝나지 않았어도 보낸다. 성공하면 KW_OK다. 응답 없음(err가 RSP_TIMEOUT), 데이터
     *           단계 시간 초과(DATA_TIMEOUT), 소프트웨어 제한 시간 초과(HOST)는 KW_ETIMEOUT이다. 다른 KW_MMC_ERR_*는 KW_EIO다.
     *           데이터 플래그가 있고 blocks가 0이거나 host->max_blocks보다 큰 경우 또는 두 데이터 플래그를 모두 설정한 경우는
     *           KW_EINVAL이다. 서브시스템의 진입점을 거치지 않았거나 내부 DMA 디스크립터가 버퍼와 맞지 않으면 보호
     *           장치(kw/guard.h)가 발동해 KW_EGUARD가 된다. 아무것도 보내지 않았고(err는 HOST) 재시도하지 않는다. 이번 요청이나
     *           이전 요청에서 내부 DMA가 정지를 확인하지 않았으면 KW_ENODEV다. 시스템 리셋까지 컨트롤러를 끄고 더는 아무것도
     *           보내지 않는다(err는 HOST). 버퍼는 호출자 소유다. 블록할 수 없는 호출자는 이미 락이 거부하므로 KW_EISR는 나오지
     *           않는다. 스레드에서만 호출한다. 인터럽트 선이 꺼져 있으면(probe, resume) 폴링한다.
     */
    int (*request)(const struct kw_device *dev, struct kw_mmc_req *req);
    /**
     * \~english @brief Apply the bus conditions; returns when the clock is stable.
     *           Stores the card clock really set in host->actual_hz (highest rate not above clock_hz; 0 when stopped). Must not
     *           be called while a transfer runs, nor within 8 card clocks of the last one: the clock may stop at once, and the
     *           caller has left the device that time. While the device is busy only the first call of an identification is
     *           allowed (400 kHz, 1 line, legacy timing; CMD0 follows): a device stuck in its programming state cannot be reached
     *           otherwise. KW_OK; KW_EINVAL: width the board does not wire, clock below the lowest rate; KW_ETIMEOUT: the
     *           controller did not take the clock change; KW_ENODEV: as for request. Thread.
     * \~korean  @brief 버스 조건을 적용하고 클록이 안정되면 반환한다.
     *           실제로 설정한 카드 클록(clock_hz 이하인 최고 속도, 정지 시 0)을 host->actual_hz에 저장한다. 클록이 즉시 멈출 수
     *           있으므로 전송 중이나 마지막 전송 뒤 카드 클록 8개가 지나기 전에는 호출하지 않는다. 호출자는 장치에 그만큼의
     *           시간을 준다. 장치가 busy일 때는 식별 과정의 첫 호출만 허용한다(400 kHz, 1선, 기존 타이밍, 이어서 CMD0). 그래야
     *           프로그래밍 상태에 멈춰 있는 장치에 접근할 수 있다. 성공은 KW_OK다. 보드에 배선되지 않은 폭이나 최저 속도보다 낮은
     *           클록이면 KW_EINVAL, 컨트롤러가 클록 변경을 받지 않으면 KW_ETIMEOUT이다. KW_ENODEV는 request와 같다. 스레드에서
     *           호출한다.
     */
    int (*set_ios)(const struct kw_device *dev, const struct kw_mmc_ios *ios);
    /**
     * \~english @brief Level of DAT0 now: 1 = low (the device is busy), 0 = high, or the controller is switched off for good
     *           (KW_ENODEV of request).
     *           Never blocks. Thread.
     * \~korean  @brief 현재 DAT0 레벨.
     *           low이면 1(장치가 busy), high이거나 컨트롤러가 완전히 꺼진 경우(request의 KW_ENODEV)에는 0이다. 블록하지 않는다.
     *           스레드에서 호출한다.
     */
    int (*card_busy)(const struct kw_device *dev);
    /**
     * \~english @brief Optional: NULL when the controller has no reset output.
     *           Pulse RST_n: low for at least 1 us, high, then at least 200 us; the clock keeps its state. The device obeys only
     *           if its EXT_CSD[162] is 1. KW_OK; KW_ENOTSUP: this instance lacks the pin control; KW_ENODEV: as for request.
     *           Thread.
     * \~korean  @brief 선택 사항.
     *           컨트롤러에 리셋 출력이 없으면 NULL이다. RST_n을 최소 1 us 동안 low로 두고 high로 올린 뒤 최소 200 us를 기다린다.
     *           클록 상태는 유지한다. 장치의 EXT_CSD[162]가 1일 때만 적용된다. 성공은 KW_OK, 이 인스턴스에 핀 제어가 없으면
     *           KW_ENOTSUP이다. KW_ENODEV는 request와 같다. 스레드에서 호출한다.
     */
    int (*hw_reset)(const struct kw_device *dev);
};
_Static_assert(sizeof(struct kw_mmc_ops) <= KW_API_NONE_OPS * sizeof(void *),
               "kw_api_none is shorter than this table: raise KW_API_NONE_OPS in kw/device.h");

/**
 * \~english @brief What the subsystem knows about the device behind a host: 64 bytes.
 *           Private to subsys/emmc.
 * \~korean  @brief 서브시스템이 파악한 호스트 뒤의 장치 정보.
 *           64바이트이며 subsys/emmc 내부에서만 쓴다.
 */
struct kw_emmc_card {
    uint32_t cid[4];                    /**<
         * \~english @brief CID as kw_mmc_req.resp; bits 7:0 of cid[0] stored as 0
         * \~korean  @brief kw_mmc_req.resp 형식의 CID.
         *           cid[0]의 비트 7:0은 0으로 저장한다.
         */
    uint32_t sec_count;                 /**<
         * \~english @brief blocks of the user area
         * \~korean  @brief 사용자 영역 블록 수
         */
    uint32_t boot_blocks;               /**<
         * \~english @brief blocks of EACH boot area: 256 x BOOT_SIZE_MULT; 0 = none
         * \~korean  @brief 각 부트 영역 블록 수.
         *           256 x BOOT_SIZE_MULT이며 0이면 없다.
         */
    uint32_t hz;                        /**<
         * \~english @brief card clock for data transfer; written by attach only
         * \~korean  @brief 데이터 전송용 카드 클록.
         *           attach에서만 쓴다.
         */
    uint16_t cmd6_ms;                   /**<
         * \~english @brief limit of a CMD6 busy: max(10 x [248], 500)
         * \~korean  @brief CMD6 busy 제한 시간은 max(10 x [248], 500)
         */
    uint16_t part_ms;                   /**<
         * \~english @brief limit of a partition switch: max(10 x [199], 500)
         * \~korean  @brief 파티션 전환 제한 시간은 max(10 x [199], 500)
         */
    uint8_t  state;                     /**<
         * \~english @brief KW_EMMC_ST_*
         * \~korean  @brief KW_EMMC_ST_* 상태
         */
    uint8_t  flags;                     /**<
         * \~english @brief KW_EMMC_F_*
         * \~korean  @brief KW_EMMC_F_* 플래그
         */
    uint8_t  part_cfg;                  /**<
         * \~english @brief PARTITION_CONFIG [179] bits 7:3 as read: compared, never written
         * \~korean  @brief 읽은 그대로의 PARTITION_CONFIG [179] 비트 7:3.
         *           비교만 하고 쓰지 않는다.
         */
    uint8_t  rev;                       /**<
         * \~english @brief EXT_CSD_REV [192]
         * \~korean  @brief EXT_CSD_REV [192] 값
         */
    uint8_t  width;                     /**<
         * \~english @brief 1, 4, 8: in force
         * \~korean  @brief 현재 적용 중인 폭(1, 4, 8)
         */
    uint8_t  timing;                    /**<
         * \~english @brief KW_MMC_TIMING_*: in force
         * \~korean  @brief 현재 적용 중인 KW_MMC_TIMING_* 값
         */
    uint8_t  power_class;               /**<
         * \~english @brief value written to [187], 0 = default class
         * \~korean  @brief [187]에 쓴 값.
         *           0이면 기본 클래스
         */
    uint8_t  fails;                     /**<
         * \~english @brief re-initialisations that failed in a row
         * \~korean  @brief 연속으로 재초기화에 실패한 횟수
         */
    uint8_t  trim_mult;                 /**<
         * \~english @brief TRIM_MULT [232]
         * \~korean  @brief TRIM_MULT [232] 값
         */
    uint8_t  device_type;               /**<
         * \~english @brief DEVICE_TYPE [196]
         * \~korean  @brief DEVICE_TYPE [196] 값
         */
    uint8_t  sleep_exp;                 /**<
         * \~english @brief SLEEP_NOTIFICATION_TIME [216]: 10 us x 2^n (rev >= 7)
         * \~korean  @brief SLEEP_NOTIFICATION_TIME [216]의 시간은 10 us x 2^n(rev >= 7)
         */
    uint8_t  lost;                      /**<
         * \~english @brief cache option: a CMD0 dropped acknowledged data; reported once
         * \~korean  @brief 캐시 옵션.
         *           CMD0으로 이미 확인 응답한 데이터를 잃었다. 한 번만 알린다.
         */
    uint8_t  area;                      /**<
         * \~english @brief the area that is selected, as the device has confirmed it: 0 to 2; 0xFF: a CMD6 that changes it is
         *           under way or has failed
         * \~korean  @brief 장치가 확인한 현재 영역은 0~2다.
         *           변경하는 CMD6가 진행 중이거나 실패했으면 0xFF다.
         */
    uint8_t  size_doubt;                /**<
         * \~english @brief kw_emmc_info.size_doubt
         * \~korean  @brief kw_emmc_info.size_doubt 값
         */
    uint8_t  shift;                     /**<
         * \~english @brief what a command says for block n is n << shift: 0 with KW_EMMC_F_SECTOR, else 9.
         *           The last check compares the two
         * \~korean  @brief 명령에서 블록 n의 주소는 n << shift다.
         *           KW_EMMC_F_SECTOR이면 shift는 0, 아니면 9다. 마지막 검사에서 두 값을 비교한다.
         */
    uint8_t  reserved;
    struct kw_seal top_user, top_boot;  /**<
         * \~english @brief sec_count and boot_blocks once more, from the second reading of the device: for the last check before
         *           a command (kw/guard.h)
         * \~korean  @brief 장치에서 두 번째로 읽은 sec_count와 boot_blocks 사본.
         *           명령 직전의 마지막 검사(kw/guard.h)에 쓴다.
         */
};
/**
 * \~english @brief Values of kw_emmc_card.state.
 * \~korean  @brief kw_emmc_card.state 값
 */
#define KW_EMMC_ST_NONE     0u          /**<
     * \~english @brief not attached (never probed, suspended, removed)
     * \~korean  @brief 연결 안 됨(probe 전, 절전 또는 제거)
     */
#define KW_EMMC_ST_READY    1u          /**<
     * \~english @brief in transfer state, modes set, user area selected
     * \~korean  @brief 전송 상태이며 모드 설정과 사용자 영역 선택을 마쳤다.
     */
#define KW_EMMC_ST_STALE    2u          /**<
     * \~english @brief must be re-initialised before the next command
     * \~korean  @brief 다음 명령 전에 재초기화해야 한다.
     */
#define KW_EMMC_ST_QUIET    3u          /**<
     * \~english @brief kw_emmc_quiesce() ran: refused until kw_emmc_restart()
     * \~korean  @brief kw_emmc_quiesce()를 실행했다.
     *           kw_emmc_restart()까지 거부한다.
     */
#define KW_EMMC_ST_FAILED   4u          /**<
     * \~english @brief re-initialisation failed twice: KW_EIO until resume
     * \~korean  @brief 재초기화에 두 번 실패했다.
     *           resume까지 KW_EIO를 반환한다.
     */
/**
 * \~english @brief Bits of kw_emmc_card.flags and kw_emmc_info.flags.
 * \~korean  @brief kw_emmc_card.flags와 kw_emmc_info.flags의 비트
 */
#define KW_EMMC_F_SECTOR    0x01u       /**<
     * \~english @brief addresses are sector numbers (OCR bit 30), else byte addresses
     * \~korean  @brief 주소가 섹터 번호(OCR 비트 30)다.
     *           아니면 바이트 주소다.
     */
#define KW_EMMC_F_CACHE     0x02u       /**<
     * \~english @brief the volatile cache is on
     * \~korean  @brief 휘발성 캐시가 켜져 있다.
     */
#define KW_EMMC_F_TRIM      0x04u       /**<
     * \~english @brief SEC_FEATURE_SUPPORT bit 4
     * \~korean  @brief SEC_FEATURE_SUPPORT의 비트 4
     */
#define KW_EMMC_F_DISCARD   0x08u       /**<
     * \~english @brief EXT_CSD_REV >= 6
     * \~korean  @brief EXT_CSD_REV가 6 이상(>= 6)
     */
#define KW_EMMC_F_RST_N     0x10u       /**<
     * \~english @brief RST_n_FUNCTION [162] == 1
     * \~korean  @brief RST_n_FUNCTION [162] == 1일 때
     */
#define KW_EMMC_F_NOTIFY    0x20u       /**<
     * \~english @brief POWER_OFF_NOTIFICATION [34] was set to 1
     * \~korean  @brief POWER_OFF_NOTIFICATION [34]를 1로 설정했다.
     */
#define KW_EMMC_F_REL_WR    0x40u       /**<
     * \~english @brief WR_REL_PARAM bit 2 (EN_REL_WR)
     * \~korean  @brief WR_REL_PARAM의 비트 2(EN_REL_WR)
     */
#define KW_EMMC_F_DIRTY     0x80u       /**<
     * \~english @brief cache option: written since the last flush
     * \~korean  @brief 캐시 옵션.
     *           마지막 플러시 뒤에 쓴 적이 있다.
     */

/**
 * \~english @brief Bits of kw_mmc_host.caps: what the controller can do on this board.
 * \~korean  @brief kw_mmc_host.caps 비트.
 *           이 보드에서 컨트롤러가 지원하는 기능이다.
 */
#define KW_MMC_CAP_4BIT     0x01u       /**<
     * \~english @brief 4 data lines are wired
     * \~korean  @brief 데이터 선 4개가 연결돼 있다.
     */
#define KW_MMC_CAP_8BIT     0x02u       /**<
     * \~english @brief 8 data lines are wired
     * \~korean  @brief 데이터 선 8개가 연결돼 있다.
     */
#define KW_MMC_CAP_HS       0x04u       /**<
     * \~english @brief high-speed timing allowed (cap-mmc-highspeed)
     * \~korean  @brief 고속 타이밍 허용(cap-mmc-highspeed)
     */
#define KW_MMC_CAP_HW_RESET 0x08u       /**<
     * \~english @brief hw_reset works on this board (cap-mmc-hw-reset)
     * \~korean  @brief 이 보드에서 hw_reset 사용 가능(cap-mmc-hw-reset)
     */
#define KW_MMC_CAP_DMA      0x10u       /**<
     * \~english @brief internal DMA is in use for aligned buffers
     * \~korean  @brief 정렬된 버퍼에 내부 DMA 사용 중
     */

/**
 * \~english @brief Class part of a host: the FIRST member of the data of every host driver, so dev->data points at it.
 * \~korean  @brief 호스트에서 클래스가 관리하는 부분.
 *           모든 호스트 드라이버 데이터의 첫 멤버여서 dev->data가 이 부분을 가리킨다.
 */
struct kw_mmc_host {
    kw_drv_mutex_t lock;                /**<
         * \~english @brief the device lock: every command sequence runs under it
         * \~korean  @brief 장치 락.
         *           모든 명령 시퀀스는 이 락을 잡고 실행한다.
         */
    kw_drv_spin_t  irq_lock;            /**<
         * \~english @brief interrupt handler against thread, see kw_drv_wait()
         * \~korean  @brief 인터럽트 핸들러와 스레드의 동시 접근을 막는다.
         *           kw_drv_wait() 참고
         */
    struct kw_drv_wait wait;            /**<
         * \~english @brief completion of the running request
         * \~korean  @brief 진행 중인 요청의 완료 신호
         */
    uint32_t f_max;                     /**<
         * \~english @brief highest card clock for this board: max-frequency of the node
         * \~korean  @brief 이 보드의 최대 카드 클록.
         *           노드의 max-frequency 값
         */
    uint32_t actual_hz;                 /**<
         * \~english @brief card clock in force, 0 = stopped; written by set_ios
         * \~korean  @brief 현재 카드 클록.
         *           0이면 정지. set_ios에서 쓴다.
         */
    uint16_t max_blocks;                /**<
         * \~english @brief most blocks per request, 1 ..
         *           65535; written by the driver
         * \~korean  @brief 요청당 최대 블록 수 1 ..
         *           65535. 드라이버가 쓴다.
         */
    uint8_t  caps;                      /**<
         * \~english @brief KW_MMC_CAP_*
         * \~korean  @brief KW_MMC_CAP_* 기능 비트
         */
    uint8_t  stuck;                     /**<
         * \~english @brief KW_MMC_STUCK_*: the controller did not confirm a stop of its internal DMA.
         *           Its clocks are off until the system is reset; kept over a new probe. 0: it works
         * \~korean  @brief KW_MMC_STUCK_*는 컨트롤러가 내부 DMA의 정지를 확인하지 못했다는 뜻이다.
         *           시스템 리셋까지 클록이 꺼지며 다시 probe해도 이 상태를 유지한다. 0이면 정상이다.
         */
    struct kw_emmc_card card;
};
/**
 * \~english @brief Values of kw_mmc_host.stuck.
 * \~korean  @brief kw_mmc_host.stuck 값
 */
#define KW_MMC_STUCK_FENCED 1u          /**<
     * \~english @brief its bus clock is off at the clock controller
     * \~korean  @brief 클록 컨트롤러에서 해당 버스 클록을 껐다.
     */
#define KW_MMC_STUCK_LOOSE  2u          /**<
     * \~english @brief nothing keeps it from the bus: what it was given stays mapped
     * \~korean  @brief 버스 접근을 막을 수 없어 이미 넘긴 영역의 매핑을 유지한다.
     */

#ifdef __cplusplus
}
#endif
#endif /* KW_DRIVERS_MMC_H / KW_DRIVERS_MMC_H 헤더 가드 */
