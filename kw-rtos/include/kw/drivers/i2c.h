/**
 * @file
 * \~english @brief Class "i2c" (KW_CLASS_I2C): I2C buses.
 *           The system is the controller (master) of the bus; with KW_CFG_I2C_TARGET it is a target (slave) on it as well, under
 *           one or several addresses of its own. A target is served in the interrupt handler; kw/drivers/i2c_map.h builds
 *           commands with sub-address, length, parameters and data on top of it.
 *
 *           A device on a bus is a pair { bus, 7-bit address } from its node in the devicetree. Every call takes the lock of the
 *           bus once and tests under it that the controller is ready; kw_i2c_lock() keeps the bus for a sequence of transfers.
 *
 *           Contexts: "thread" is a thread with interrupts enabled that holds no spinlock, "boot" the time before the calling
 *           core schedules, "any" also an interrupt handler. A call from another context than its comment names returns KW_EISR
 *           where it would have to wait.
 * \~korean  @brief I2C 버스 클래스 "i2c"(KW_CLASS_I2C).
 *           시스템은 버스의 컨트롤러(마스터)다. KW_CFG_I2C_TARGET을 켜면 자체 주소를 하나 이상 가진 타깃(슬레이브) 역할도 한다.
 *           타깃 처리는 인터럽트 핸들러에서 한다. kw/drivers/i2c_map.h는 그 위에 하위 주소, 길이, 매개변수와 데이터가 있는 명령을
 *           구현한다. 버스의 장치는 devicetree 노드에서 얻은 { 버스, 7비트 주소 } 쌍이다. 호출할 때마다 버스 락을 한 번 잡고
 *           컨트롤러가 준비됐는지 확인한다. kw_i2c_lock()으로 여러 전송 동안 버스를 계속 점유할 수 있다. 호출 문맥에서 "스레드"는
 *           인터럽트를 켜고 스핀락을 잡지 않은 스레드다. "부팅"은 호출한 코어가 스케줄링을 시작하기 전이며 "어느 문맥에서나"에는
 *           인터럽트 핸들러도 포함한다. 설명에 없는 문맥에서 호출해 기다려야 하는 경우 KW_EISR를 반환한다.
 */
#ifndef KW_DRIVERS_I2C_H
#define KW_DRIVERS_I2C_H

#include <stddef.h>
#include <stdint.h>
#include <kw/device.h>
#include <kw/drv_os.h>

/**
 * \~english @brief One message of a transfer: 8 bytes.
 *           A transfer is START, message 0, repeated START, message 1, ..., STOP; every message begins with the address byte.
 * \~korean  @brief 전송의 메시지 하나.
 *           8바이트다. 전송은 START, 메시지 0, 반복 START, 메시지 1, ..., STOP 순서다. 각 메시지는 주소 바이트로 시작한다.
 */
struct kw_i2c_msg {
    uint8_t *buf;                   /**<
         * \~english @brief data to send, or room for the data to receive; NULL only with len 0
         * \~korean  @brief 보낼 데이터 또는 받을 데이터를 담을 공간.
         *           len이 0일 때만 NULL 허용
         */
    uint16_t len;                   /**<
         * \~english @brief bytes; 0 = address only (needs KW_I2C_CAP_ZERO_LEN)
         * \~korean  @brief 바이트 수.
         *           0이면 주소만 보낸다(KW_I2C_CAP_ZERO_LEN 필요).
         */
    uint8_t  flags;                 /**<
         * \~english @brief KW_I2C_M_*
         * \~korean  @brief KW_I2C_M_* 플래그
         */
    uint8_t  reserved;              /**<
         * \~english @brief 0
         * \~korean  @brief 값은 0
         */
};
#define KW_I2C_M_WRITE 0x00u        /**<
     * \~english @brief controller -> target
     * \~korean  @brief 컨트롤러에서 타깃으로 전송
     */
#define KW_I2C_M_READ  0x01u        /**<
     * \~english @brief target -> controller; the controller answers the last byte with NACK
     * \~korean  @brief 타깃에서 컨트롤러로 전송.
     *           컨트롤러는 마지막 바이트에 NACK으로 답한다.
     */

/**
 * \~english @brief What a controller can do: its driver tells the class in kw_i2c_bus_init().
 * \~korean  @brief 컨트롤러가 지원하는 기능.
 *           드라이버가 kw_i2c_bus_init()에서 클래스에 알린다.
 */
#define KW_I2C_CAP_ZERO_LEN 0x01u   /**<
     * \~english @brief messages of length 0
     * \~korean  @brief 길이가 0인 메시지 지원
     */
#define KW_I2C_CAP_RECOVER  0x02u   /**<
     * \~english @brief has the operation recover
     * \~korean  @brief recover 연산 지원
     */

/* ---- the system as target: events ------------------------------------------------------------------------
 * 시스템이 타깃일 때의 이벤트 */
/**
 * \~english @brief Values and types stand here with every KW_CFG_I2C_TARGET: the keys of the class are then the same with and
 *           without it.
 * \~korean  @brief KW_CFG_I2C_TARGET 값과 관계없이 여기서 값과 형식을 정의하므로 옵션을 켜거나 꺼도 클래스 키가 같다.
 */

/**
 * \~english @brief What another controller does with one of our addresses is an EXCHANGE: from its START to STOP, to a repeated
 *           START or to an error.
 *           The handler of the address is told about it in blocks of bytes; a byte is a block of 1. The handler says with every
 *           answer how many bytes the next event covers, and inside a block nobody calls it.
 * \~korean  @brief 다른 컨트롤러가 우리 주소 하나와 START부터 STOP, 반복 START 또는 오류까지 주고받는 것을 한 번의 교환이라고
 *           한다.
 *           주소의 핸들러는 바이트 블록 단위로 통지를 받는다. 1바이트도 블록이다. 핸들러는 응답할 때마다 다음 이벤트의 바이트
 *           수를 정한다. 블록 중간에는 핸들러를 호출하지 않는다.
 */
#define KW_I2C_TEV_START 0u         /**<
     * \~english @brief own address seen: x->addr, x->flags.
     *           Write: may set x->buf and x->len, the room of the first block (preset: 1 byte). Read: may give the first block at
     *           once (preset: none, and a TX event follows)
     * \~korean  @brief 자체 주소를 감지했다.
     *           x->addr와 x->flags를 확인한다. 쓰기에서는 x->buf와 x->len에 첫 블록을 받을 공간을 지정할 수 있다(기본 1바이트).
     *           읽기에서는 첫 블록을 바로 줄 수 있다(기본은 없음. 이 경우 TX 이벤트가 이어진다).
     */
#define KW_I2C_TEV_RX    1u         /**<
     * \~english @brief the block x->buf[0 ..
     *           x->len) is full. The result answers its last byte; the block is used again for the next bytes unless the handler
     *           sets another
     * \~korean  @brief x->buf[0 ..
     *           x->len) 블록이 찼다. 반환값이 마지막 바이트에 대한 응답이다. 핸들러가 다른 블록을 지정하지 않으면 다음 바이트에도
     *           같은 블록을 쓴다.
     */
#define KW_I2C_TEV_TX    2u         /**<
     * \~english @brief more is wanted: set x->buf and x->len (1 or more)
     * \~korean  @brief 데이터를 더 요청한다.
     *           x->buf와 x->len(1 이상)을 설정한다.
     */
#define KW_I2C_TEV_END   3u         /**<
     * \~english @brief the exchange is over: x->status is KW_I2C_END_STOP, KW_I2C_END_RESTART, KW_EIO (bus error, overrun, reset
     *           of the controller) or KW_ETIMEOUT (a hold took too long).
     *           x->count: its data bytes. x->len: write: bytes in x->buf since the last RX event; read: bytes of the last block
     *           that went out. The result is ignored
     * \~korean  @brief 교환이 끝났다.
     *           x->status는 KW_I2C_END_STOP, KW_I2C_END_RESTART, KW_EIO(버스 오류, 오버런, 컨트롤러 리셋) 또는 KW_ETIMEOUT(클록을
     *           너무 오래 잡음)이다. x->count는 교환한 데이터 바이트 수다. x->len은 쓰기라면 마지막 RX 이벤트 뒤 x->buf에 들어온
     *           바이트 수, 읽기라면 마지막 블록에서 내보낸 바이트 수다. 반환값은 무시한다.
     */
/**
 * \~english @brief Results of a handler.
 * \~korean  @brief 핸들러의 반환값
 */
#define KW_I2C_T_ACK   0            /**<
     * \~english @brief START, RX: acknowledge.
     *           TX: the data is in x->buf, x->len
     * \~korean  @brief START와 RX에는 ACK로 답한다.
     *           TX에서는 x->buf와 x->len이 데이터를 가리킨다.
     */
#define KW_I2C_T_HOLD  1            /**<
     * \~english @brief hold the clock line until kw_i2c_target_reply(x->bus, x->token, ...).
     *           A controller without KW_I2C_TCAP_HOLD refuses instead, and that is counted
     * \~korean  @brief kw_i2c_target_reply(x->bus, x->token, ...)를 호출할 때까지 클록 선을 잡아 둔다.
     *           KW_I2C_TCAP_HOLD가 없는 컨트롤러는 대신 거부하고 횟수를 센다.
     */
#define KW_I2C_T_NACK  (-1)         /**<
     * \~english @brief or any other negative value.
     *           START: the address is refused and no further event comes (without KW_I2C_TCAP_ADDR_NACK: every byte is refused,
     *           0xFF is sent). RX: this byte is refused (without KW_I2C_TCAP_BYTE_NACK: the next one). TX: 0xFF is sent to the
     *           end
     * \~korean  @brief 다른 음수도 같다.
     *           START에서는 주소를 거부하며 이후 이벤트가 없다(KW_I2C_TCAP_ADDR_NACK이 없으면 모든 바이트를 거부하고 0xFF를
     *           보낸다). RX에서는 이 바이트를 거부한다(KW_I2C_TCAP_BYTE_NACK이 없으면 다음 바이트). TX에서는 끝까지 0xFF를
     *           보낸다.
     */
/**
 * \~english @brief x->flags
 * \~korean  @brief x->flags 값
 */
#define KW_I2C_TF_READ    0x01u     /**<
     * \~english @brief the other controller reads
     * \~korean  @brief 상대 컨트롤러가 읽는다.
     */
#define KW_I2C_TF_RESTART 0x02u     /**<
     * \~english @brief the START was a repeated one: no STOP since the exchange before
     * \~korean  @brief 반복 START다.
     *           이전 교환 이후 STOP이 없었다.
     */
#define KW_I2C_TF_GENCALL 0x04u     /**<
     * \~english @brief general call: address 0
     * \~korean  @brief 일반 호출.
     *           주소는 0이다.
     */
/**
 * \~english @brief x->status of an exchange without error
 * \~korean  @brief 오류 없이 끝난 교환의 x->status
 */
#define KW_I2C_END_STOP    0
#define KW_I2C_END_RESTART 1        /**<
     * \~english @brief ended by a repeated START, whoever it addresses
     * \~korean  @brief 어느 주소로 향하든 반복 START로 끝났다.
     */

/**
 * \~english @brief The exchange of a controller: 24 bytes.
 *           For the handler only inside its call. buf and len always describe the block that the next RX or TX event reports. A
 *           buffer has to live until END, or until the target is unregistered or cut.
 * \~korean  @brief 컨트롤러의 교환 정보.
 *           24바이트이며 핸들러가 호출된 동안에만 쓴다. buf와 len은 항상 다음 RX나 TX 이벤트가 보고할 블록을 나타낸다. 버퍼는 END
 *           또는 타깃의 등록 해제나 연결 차단까지 유지해야 한다.
 */
struct kw_i2c_txn {
    uint8_t *buf;                   /**<
         * \~english @brief the block; for a read it is only read through
         * \~korean  @brief 데이터 블록.
         *           읽기 요청에서는 이 버퍼를 읽기만 한다.
         */
    uint16_t len;                   /**<
         * \~english @brief its bytes
         * \~korean  @brief 블록의 바이트 수
         */
    uint16_t pos;                   /**<
         * \~english @brief those that are done.
         *           Class and driver
         * \~korean  @brief 이미 처리한 바이트 수.
         *           클래스와 드라이버가 쓴다.
         */
    uint16_t count;                 /**<
         * \~english @brief data bytes of the exchange reported so far, modulo 65536
         * \~korean  @brief 지금까지 보고한 교환의 데이터 바이트 수를 65536으로 나눈 나머지
         */
    uint8_t  addr;                  /**<
         * \~english @brief the address that matched
         * \~korean  @brief 일치한 주소
         */
    uint8_t  flags;                 /**<
         * \~english @brief KW_I2C_TF_*
         * \~korean  @brief KW_I2C_TF_* 플래그
         */
    uint32_t token;                 /**<
         * \~english @brief names a hold that begins with this call; never 0
         * \~korean  @brief 이번 호출로 시작하는 클록 대기를 식별한다.
         *           0이 되지 않는다.
         */
    const struct kw_device *bus;
    int8_t   status;                /**<
         * \~english @brief END
         * \~korean  @brief END 이벤트용
         */
    uint8_t  slot, st, one;         /**<
         * \~english @brief class
         * \~korean  @brief 클래스용
         */
};
/**
 * \~english @brief Handler of an own address.
 *           arg: that of struct kw_i2c_target; event: KW_I2C_TEV_*; x: the exchange. Returns KW_I2C_T_*.
 *
 *           Every START that it answers with KW_I2C_T_ACK or KW_I2C_T_HOLD is followed by exactly one END, before the next START.
 *
 *           It runs in the interrupt handler of the controller (or in a thread that polls the controller, before the kernel
 *           runs), with interrupts masked and bus.irq_lock held, and the clock of the bus stands still meanwhile: keep it short.
 *           It may call what kw/kw.h marks "any context" or "interrupt with KW_NO_WAIT", read and write registers, and call other
 *           devices where they allow any context. It calls no kw_i2c_*() function of the same controller and nothing that waits.
 * \~korean  @brief 자체 주소 하나의 핸들러.
 *           arg는 struct kw_i2c_target의 인자, event는 KW_I2C_TEV_*, x는 교환 정보다. KW_I2C_T_*를 반환한다. START에
 *           KW_I2C_T_ACK나 KW_I2C_T_HOLD로 답하면 다음 START 전에 반드시 END가 한 번 온다. 컨트롤러의 인터럽트 핸들러에서
 *           실행한다(커널 실행 전에는 컨트롤러를 폴링하는 스레드에서 실행). 인터럽트를 마스킹하고 bus.irq_lock을 잡은 상태이며
 *           그동안 버스 클록이 멈추므로 짧게 끝낸다. kw/kw.h에서 "any context"나 "interrupt with KW_NO_WAIT"로 표시한 함수를
 *           호출하거나 레지스터를 읽고 쓸 수 있다. 다른 장치도 모든 문맥을 허용하는 함수는 호출할 수 있다. 같은 컨트롤러의
 *           kw_i2c_*() 함수나 기다리는 함수는 호출하지 않는다.
 */
typedef int (*kw_i2c_target_fn)(void *arg, uint32_t event, struct kw_i2c_txn *x);

/**
 * \~english @brief One own address: 16 bytes; may be const.
 *           It has to live, unchanged, until it is unregistered.
 * \~korean  @brief 자체 주소 하나.
 *           16바이트이며 const여도 된다. 등록을 해제할 때까지 변경 없이 유지한다.
 */
struct kw_i2c_target {
    kw_i2c_target_fn fn;
    void    *arg;
    uint16_t addr;                  /**<
         * \~english @brief 7 bits
         * \~korean  @brief 7비트 주소
         */
    uint16_t mask;                  /**<
         * \~english @brief address bits that are not compared (KW_I2C_TCAP_MASK); 0: exactly addr
         * \~korean  @brief 비교에서 제외할 주소 비트(KW_I2C_TCAP_MASK).
         *           0이면 addr와 정확히 일치해야 한다.
         */
    uint16_t hold_ms;               /**<
         * \~english @brief limit of one hold in milliseconds; 0: KW_CFG_I2C_TARGET_HOLD_MS
         * \~korean  @brief 한 번에 클록을 잡아 둘 수 있는 최대 시간(ms).
         *           0이면 KW_CFG_I2C_TARGET_HOLD_MS
         */
    uint16_t flags;                 /**<
         * \~english @brief KW_I2C_TGT_*
         * \~korean  @brief KW_I2C_TGT_* 플래그
         */
};
#define KW_I2C_TGT_GENCALL 0x01u    /**<
     * \~english @brief answer to a general call (a write to address 0), too: KW_I2C_TCAP_GENCALL
     * \~korean  @brief 일반 호출(주소 0으로 쓰기)에도 응답한다.
     *           KW_I2C_TCAP_GENCALL 필요
     */
#define KW_I2C_TGT_WAKE    0x02u    /**<
     * \~english @brief the controller may be suspended all the same, and then its address wakes the system: KW_I2C_TCAP_WAKE.
     *           The clock is held until kw_pm_resume() has resumed the controller
     * \~korean  @brief 컨트롤러가 절전 상태에 들어갈 수 있으며 이때 자체 주소로 시스템을 깨운다(KW_I2C_TCAP_WAKE).
     *           kw_pm_resume()이 컨트롤러를 다시 가동할 때까지 클록을 잡아 둔다.
     */

/**
 * \~english @brief Counters of a controller, each modulo 65536.
 * \~korean  @brief 컨트롤러의 카운터.
 *           각각 65536에서 0으로 돌아간다.
 */
struct kw_i2c_tstat {
    uint16_t fill;                  /**<
         * \~english @brief bytes 0xFF sent because there was no data
         * \~korean  @brief 데이터가 없어 0xFF를 보낸 바이트 수
         */
    uint16_t refused;               /**<
         * \~english @brief START refused by the handler; holds that the controller cannot do
         * \~korean  @brief 핸들러가 START를 거부한 횟수와 컨트롤러가 지원하지 않는 클록 대기 횟수
         */
    uint16_t hold_timeout;          /**<
         * \~english @brief holds that took too long
         * \~korean  @brief 클록을 너무 오래 잡은 횟수
         */
    uint16_t errors;                /**<
         * \~english @brief exchanges that ended with an error of the bus
         * \~korean  @brief 버스 오류로 끝난 교환 횟수
         */
};

/**
 * \~english @brief What a controller can do in the target role: its driver tells the class in kw_i2c_target_init().
 * \~korean  @brief 타깃 역할로 쓸 수 있는 컨트롤러 기능.
 *           드라이버가 kw_i2c_target_init()에서 클래스에 알린다.
 */
#define KW_I2C_TCAP_HOLD      0x01u /**<
     * \~english @brief hold the clock as long as the driver wants
     * \~korean  @brief 드라이버가 원하는 동안 클록을 잡아 둘 수 있다.
     */
#define KW_I2C_TCAP_ADDR_NACK 0x02u /**<
     * \~english @brief refuse an address after the handler has seen it
     * \~korean  @brief 핸들러가 주소를 확인한 뒤 거부할 수 있다.
     */
#define KW_I2C_TCAP_BYTE_NACK 0x04u /**<
     * \~english @brief refuse a byte after the handler has seen it
     * \~korean  @brief 핸들러가 바이트를 확인한 뒤 거부할 수 있다.
     */
#define KW_I2C_TCAP_MASK      0x08u /**<
     * \~english @brief address bits that are not compared
     * \~korean  @brief 비교하지 않는 주소 비트
     */
#define KW_I2C_TCAP_GENCALL   0x10u /**<
     * \~english @brief answer to a general call
     * \~korean  @brief 일반 호출에 응답할 수 있다.
     */
#define KW_I2C_TCAP_WAKE      0x20u /**<
     * \~english @brief see its address while the controller is suspended
     * \~korean  @brief 컨트롤러가 절전 상태에서도 자체 주소를 감지한다.
     */
#define KW_I2C_TCAP_SENT      0x40u /**<
     * \~english @brief tell that the byte fetched last was not sent.
     *           Without: x->count of a read is an upper bound
     * \~korean  @brief 마지막으로 가져온 바이트를 보내지 않았음을 알릴 수 있다.
     *           이 기능이 없으면 읽기의 x->count는 상한값이다.
     */

/**
 * \~english @brief Operations of a controller driver.
 *           The mandatory ones come first: "mandatory-ops": 2 in classes.json.
 * \~korean  @brief 컨트롤러 드라이버의 연산.
 *           필수 연산이 앞에 온다(classes.json의 "mandatory-ops"는 2).
 */
struct kw_i2c_ops {
    /**
     * \~english @brief Mandatory.
     *           The class calls them with the bus lock held, the controller ready and the arguments checked.
     * \~korean  @brief 필수 연산.
     *           클래스가 버스 락을 잡고 컨트롤러 준비 상태와 인자를 확인한 뒤 호출한다.
     */

    /**
     * \~english @brief Runs the whole transfer for the 7-bit address addr.
     *           Each message may take kw_i2c_msg_timeout_us() at most. KW_OK: all messages are done; KW_ENODEV: address not
     *           acknowledged; KW_EIO: data byte not acknowledged; KW_EAGAIN: arbitration lost; KW_EBUSY: bus not free before
     *           START; KW_ETIMEOUT. After any result but KW_EAGAIN the controller has sent STOP. If it could not, because the
     *           clock line is held, it has released the lines, and the next transfers return KW_EBUSY until its STOP went out (it
     *           tries first thing in every transfer) or recover() has freed the bus. Thread or boot.
     * \~korean  @brief 7비트 주소 addr에 대한 전송 전체를 실행한다.
     *           메시지마다 최대 kw_i2c_msg_timeout_us()까지 걸릴 수 있다. 모든 메시지가 끝나면 KW_OK, 주소에 ACK가 없으면
     *           KW_ENODEV, 데이터 바이트에 ACK가 없으면 KW_EIO, 중재에서 지면 KW_EAGAIN, START 전에 버스가 사용 중이면 KW_EBUSY,
     *           시간 초과면 KW_ETIMEOUT이다. KW_EAGAIN 외에는 컨트롤러가 STOP을 보낸다. 클록 선이 잡혀 있어 보내지 못했다면 선을
     *           놓는다. 이후 전송은 STOP을 보낼 때까지(전송마다 맨 먼저 시도) 또는 recover()가 버스를 풀 때까지 KW_EBUSY를
     *           반환한다. 스레드나 부팅 중에 호출한다.
     */
    int (*xfer)(const struct kw_device *dev, uint16_t addr, const struct kw_i2c_msg *msgs, uint32_t num);
    /**
     * \~english @brief Programs the bus speed: the highest rate of SCL that the IP can make and that is not above hz.
     *           KW_OK; KW_EINVAL: hz is below what the IP can do. Thread or boot.
     * \~korean  @brief 버스 속도를 IP가 낼 수 있는 SCL 속도 중 hz 이하의 최댓값으로 설정한다.
     *           성공은 KW_OK, hz가 IP의 최저 속도보다 낮으면 KW_EINVAL이다. 스레드나 부팅 중에 호출한다.
     */
    int (*set_speed)(const struct kw_device *dev, uint32_t hz);

    /**
     * \~english @brief Optional.
     * \~korean  @brief 선택 사항
     */

    /**
     * \~english @brief Frees a bus that a target holds (SDA low): up to 9 clock pulses, then STOP.
     *           KW_OK: the bus is free; KW_ETIMEOUT: it is still held. Thread or boot.
     * \~korean  @brief 타깃이 잡고 있는 버스(SDA가 low)를 푼다.
     *           클록 펄스를 최대 9번 보낸 뒤 STOP을 보낸다. 버스가 풀리면 KW_OK, 여전히 잡혀 있으면 KW_ETIMEOUT이다. 스레드나
     *           부팅 중에 호출한다.
     */
    int (*recover)(const struct kw_device *dev);
#if KW_CFG_I2C_TARGET
    /**
     * \~english @brief The target role: both, or neither.
     *           target_set: t != NULL: own address number `slot` answers to t->addr with t->mask and t->flags, whatever it was
     *           before. NULL: it answers no more: after the return no START is reported for it. An exchange that is in progress
     *           goes on: the class refuses the rest of it. The device may be suspended. KW_OK, or < 0 and nothing has changed.
     *           Thread.
     * \~korean  @brief 타깃 역할은 두 연산을 모두 제공하거나 모두 생략한다.
     *           target_set에서 t != NULL이면 이전 설정에 관계없이 자체 주소 번호 `slot`이 t->mask와 t->flags에 따라 t->addr에
     *           응답한다. NULL이면 더는 응답하지 않으며 반환 후 이 주소에 대해 START를 보고하지 않는다. 진행 중인 교환은
     *           이어지지만 클래스가 나머지를 거부한다. 장치가 절전 상태여도 된다. 성공은 KW_OK, 결과가 < 0이면 아무것도 바뀌지
     *           않았다. 스레드에서 호출한다.
     */
    int (*target_set)(const struct kw_device *dev, uint32_t slot, const struct kw_i2c_target *t);
    /**
     * \~english @brief Goes on where a KW_I2C_T_HOLD or KW_I2C_TX_HOLD has stopped: answers the address or the byte with
     *           `verdict` (KW_I2C_T_ACK or KW_I2C_T_NACK), or fetches the byte that was wanted with kw_i2c_target_tx().
     *           bus.irq_lock held.
     * \~korean  @brief KW_I2C_T_HOLD 또는 KW_I2C_TX_HOLD로 멈춘 곳에서 계속한다.
     *           주소나 바이트에 `verdict`(KW_I2C_T_ACK 또는 KW_I2C_T_NACK)로 답하거나 kw_i2c_target_tx()로 요청한 바이트를
     *           가져온다. bus.irq_lock을 잡은 상태다.
     */
    void (*target_resume)(const struct kw_device *dev, int verdict);
#endif
};

/**
 * \~english @brief Class part of a bus: the FIRST member of struct <driver>_data of every I2C controller driver.
 *           48 bytes, with KW_CFG_I2C_TARGET 136 (48 of them a timer) and 4 for every own address.
 * \~korean  @brief 버스에서 클래스가 관리하는 부분.
 *           모든 I2C 컨트롤러 드라이버의 struct <driver>_data 첫 멤버다. 48바이트이며 KW_CFG_I2C_TARGET을 켜면 136바이트(그중
 *           48바이트는 타이머)에 자체 주소마다 4바이트씩 더해진다.
 */
struct kw_i2c_bus {
    kw_drv_mutex_t lock;            /**<
         * \~english @brief one transfer at a time (recursive)
         * \~korean  @brief 한 번에 한 건만 전송한다(재귀 잠금).
         */
    uint32_t hz;                    /**<
         * \~english @brief speed in force, as it was asked for
         * \~korean  @brief 현재 적용한 속도의 요청값
         */
    uint16_t timeout_ms;            /**<
         * \~english @brief allowance per message beyond its own bit times; first KW_CFG_I2C_TIMEOUT_MS
         * \~korean  @brief 메시지별 비트 전송 시간에 더할 여유 시간.
         *           초깃값은 KW_CFG_I2C_TIMEOUT_MS
         */
    uint16_t byte_us;               /**<
         * \~english @brief 9 bit times in microseconds, rounded up: at most 64286
         * \~korean  @brief 9비트 전송 시간을 마이크로초 단위로 올림한 값.
         *           최대 64286
         */
    uint16_t max_len;               /**<
         * \~english @brief longest message of the controller; 0 = 65535
         * \~korean  @brief 컨트롤러의 최대 메시지 길이.
         *           0이면 65535
         */
    uint8_t  max_msgs;              /**<
         * \~english @brief most messages per transfer; 0 = no limit
         * \~korean  @brief 전송당 최대 메시지 수.
         *           0이면 제한 없음
         */
    uint8_t  caps;                  /**<
         * \~english @brief KW_I2C_CAP_*
         * \~korean  @brief KW_I2C_CAP_* 기능 비트
         */
    /**
     * \~english @brief For the driver: what its handler shares with threads.
     *           The class takes it for the target role, and holds it when it calls the handler of a target.
     * \~korean  @brief 드라이버의 핸들러와 스레드가 공유하는 데이터를 보호한다.
     *           클래스가 타깃 역할을 처리할 때 잡으며 타깃 핸들러를 부르는 동안에도 유지한다.
     */
    kw_drv_spin_t irq_lock;
#if KW_CFG_I2C_TARGET
    uint8_t  tcaps, tslots;         /**<
         * \~english @brief KW_I2C_TCAP_*; own addresses, 0: no target role
         * \~korean  @brief KW_I2C_TCAP_* 기능과 자체 주소 수.
         *           0이면 타깃 역할 없음
         */
    uint8_t  held_ev, nreg;         /**<
         * \~english @brief event that is held; own addresses in use (bus lock)
         * \~korean  @brief 대기 중인 이벤트와 사용 중인 자체 주소 수(버스 락으로 보호)
         */
    const struct kw_i2c_target *tgt[KW_CFG_I2C_TARGET_SLOTS];
    struct kw_i2c_txn t;            /**<
         * \~english @brief the exchange
         * \~korean  @brief 교환 정보
         */
    struct kw_i2c_tstat tstat;
    uint32_t hold_end;              /**<
         * \~english @brief low half of the tick at which the hold is over
         * \~korean  @brief 클록 대기가 끝나는 틱의 하위 절반
         */
    kw_timer_t hold;
#endif
};
#define KW_I2C_MIN_HZ 140u          /**<
     * \~english @brief below it the time limit of the longest message does not fit 32 bits: refused
     * \~korean  @brief 이보다 낮으면 최대 길이 메시지의 제한 시간이 32비트에 들어가지 않아 거부한다.
     */

/* ---- what a controller driver calls ------------------------------------------------------------------
 * 컨트롤러 드라이버에서 호출하는 함수 */
/**
 * \~english @brief Returns the time limit of one message of len bytes in microseconds: timeout_ms + (len + 1) x 9 bit times,
 *           which fits 32 bits for every message.
 *           Any context.
 * \~korean  @brief len바이트 메시지 하나의 제한 시간을 마이크로초 단위로 반환한다.
 *           timeout_ms에 (len + 1) x 9비트 전송 시간을 더하며 모든 메시지에서 32비트에 들어간다. 어느 문맥에서나 호출할 수 있다.
 */
static inline uint32_t kw_i2c_msg_timeout_us(const struct kw_i2c_bus *b, uint32_t len)
{
    return (uint32_t)b->timeout_ms * 1000u + (len + 1u) * b->byte_us;
}
/**
 * \~english @brief Fills the class part and programs the speed hz with set_speed() of the driver.
 *           For probe(), once; resume() programs bus.hz again by itself. caps: KW_I2C_CAP_*; max_len, max_msgs: limits of the
 *           controller per message (at most 65535) and per transfer (at most 255), 0 = none. KW_OK; KW_EINVAL: hz is below
 *           KW_I2C_MIN_HZ; else the error of set_speed(). Boot or thread.
 * \~korean  @brief 클래스 부분을 채우고 드라이버의 set_speed()로 속도 hz를 설정한다.
 *           probe()에서 한 번만 호출한다. resume()은 직접 bus.hz를 다시 설정한다. caps는 KW_I2C_CAP_* 값이다. max_len과
 *           max_msgs는 컨트롤러의 메시지당 길이 한도(최대 65535)와 전송당 메시지 수 한도(최대 255)다. 0이면 제한이 없다. 성공하면
 *           KW_OK, hz가 KW_I2C_MIN_HZ보다 낮으면 KW_EINVAL, 그 외에는 set_speed()의 오류를 반환한다. 부팅 중이나 스레드에서
 *           호출한다.
 */
int  kw_i2c_bus_init(const struct kw_device *dev, uint32_t hz, uint32_t caps, uint32_t max_len, uint32_t max_msgs);
/**
 * \~english @brief For suspend() and remove(): waits for the transfer that is running and keeps others out until
 *           kw_i2c_bus_unlock().
 *           KW_OK; KW_EISR: not locked. The result must be used. Thread.
 * \~korean  @brief suspend()와 remove()에서 진행 중인 전송을 기다리고 kw_i2c_bus_unlock()까지 다른 전송을 막는다.
 *           성공은 KW_OK, KW_EISR이면 락을 잡지 못했다. 반환값을 반드시 확인한다. 스레드에서 호출한다.
 */
__attribute__((warn_unused_result)) int kw_i2c_bus_lock(const struct kw_device *dev);
/**
 * \~english @brief Releases what kw_i2c_bus_lock() took.
 *           Thread.
 * \~korean  @brief kw_i2c_bus_lock()으로 잡은 락을 푼다.
 *           스레드에서 호출한다.
 */
void kw_i2c_bus_unlock(const struct kw_device *dev);
#if KW_CFG_I2C_TARGET
/* ---- what a controller driver calls for the target role --------------------------------------------------
 * 타깃 역할에서 컨트롤러 드라이버가 호출하는 함수 */
/**
 * \~english @brief Says what the controller can do: tcaps: KW_I2C_TCAP_*; slots: own addresses, of which the class uses
 *           KW_CFG_I2C_TARGET_SLOTS at most.
 *           In probe(), behind kw_i2c_bus_init(); a driver without the target role does not call it. Boot or thread.
 * \~korean  @brief 컨트롤러가 지원하는 기능을 알린다.
 *           tcaps는 KW_I2C_TCAP_*, slots는 자체 주소 수이며 클래스는 최대 KW_CFG_I2C_TARGET_SLOTS개만 쓴다. probe()에서
 *           kw_i2c_bus_init() 다음에 호출한다. 타깃 역할이 없는 드라이버는 호출하지 않는다. 부팅 중이나 스레드에서 호출한다.
 */
void kw_i2c_target_init(const struct kw_device *dev, uint32_t tcaps, uint32_t slots);
/**
 * \~english @brief The four calls of the interrupt handler, all with bus.irq_lock held:
 *
 *             start    own address `slot` was seen. addr: what stood on the bus; flags: KW_I2C_TF_*
 *             rx       a byte has arrived
 *             tx       a byte is wanted. Returns it, or KW_I2C_TX_HOLD
 *             end      STOP, repeated START, error or reset of the engine: once per start, before the next one. status:
 *                      KW_I2C_END_STOP, KW_I2C_END_RESTART or KW_EIO; unsent: bytes that were fetched with tx and did not go out
 *
 *           start and rx return KW_I2C_T_ACK, KW_I2C_T_NACK or KW_I2C_T_HOLD. After a hold the driver keeps the clock low,
 *           switches the interrupt of the cause off and goes on in target_resume(). When one interrupt brings an end and the next
 *           address, the end comes first. A FIFO or a DMA may move bytes straight from and to t.buf + t.pos of the class part, up
 *           to t.len, and advance t.pos; the last byte of a written block goes through rx. A driver fetches at most one byte
 *           beyond the present block ahead of the wire: tx reports a block as sent when it asks for the next one, and unsent
 *           takes back bytes of the present block only.
 * \~korean  @brief 인터럽트 핸들러에서 bus.irq_lock을 잡고 호출하는 네 함수다.
 *           start는 자체 주소 `slot`이 감지됐음을 알린다. addr는 버스에 나온 주소이며 flags는 KW_I2C_TF_*다. rx는 한 바이트가
 *           도착했음을 알린다. tx는 한 바이트를 요청하며 그 바이트나 KW_I2C_TX_HOLD를 반환한다. end는 STOP, 반복 START, 오류 또는
 *           엔진 리셋을 알린다. start마다 다음 start 전에 한 번씩 호출한다. status는 KW_I2C_END_STOP, KW_I2C_END_RESTART 또는
 *           KW_EIO다. unsent는 tx로 가져왔지만 보내지 못한 바이트 수다. start와 rx는 KW_I2C_T_ACK, KW_I2C_T_NACK 또는
 *           KW_I2C_T_HOLD를 반환한다. 대기 요청을 받으면 드라이버는 클록을 low로 잡고 해당 원인의 인터럽트를 끈 뒤
 *           target_resume()에서 계속한다. 인터럽트 하나에 종료와 다음 주소가 같이 오면 종료부터 처리한다. FIFO나 DMA는 클래스
 *           데이터의 t.buf + t.pos에서 t.len까지 직접 바이트를 주고받고 t.pos를 올릴 수 있다. 쓰기 블록의 마지막 바이트는 rx를
 *           거친다. 드라이버는 실제 전송보다 앞서 현재 블록 다음의 한 바이트까지만 가져온다. tx는 다음 블록을 요청할 때 이전
 *           블록을 보냈다고 보고하며 unsent로 되돌릴 수 있는 것은 현재 블록의 바이트뿐이다.
 */
int  kw_i2c_target_start(const struct kw_device *dev, uint32_t slot, uint32_t addr, uint32_t flags);
void kw_i2c_target_end(const struct kw_device *dev, int status, uint32_t unsent);
#define KW_I2C_TX_HOLD 0x100        /**<
     * \~english @brief no byte yet: hold the clock
     * \~korean  @brief 아직 보낼 바이트가 없으므로 클록을 잡아 둔다.
     */
/**
 * \~english @brief The ends of a block, for the two functions below.
 * \~korean  @brief 아래 두 함수에서 쓰는 블록의 양 끝
 */
int  kw_i2c_target_rx_block(const struct kw_device *dev, uint32_t byte);
int  kw_i2c_target_tx_block(const struct kw_device *dev);
static inline __attribute__((always_inline)) int kw_i2c_target_rx(const struct kw_device *dev, uint32_t byte)
{
    struct kw_i2c_txn *x = &((struct kw_i2c_bus *)dev->data)->t;
    uint32_t pos = x->pos;

    if (pos + 1u < x->len) {
        x->buf[pos] = (uint8_t)byte;
        x->pos = (uint16_t)(pos + 1u);
        return KW_I2C_T_ACK;
    }
    return kw_i2c_target_rx_block(dev, byte);
}
static inline __attribute__((always_inline)) int kw_i2c_target_tx(const struct kw_device *dev)
{
    struct kw_i2c_txn *x = &((struct kw_i2c_bus *)dev->data)->t;
    uint32_t pos = x->pos;

    if (pos < x->len) {
        x->pos = (uint16_t)(pos + 1u);
        return x->buf[pos];
    }
    return kw_i2c_target_tx_block(dev);
}
/**
 * \~english @brief kw_i2c_txn.st: the state of an exchange, for the class core.
 * \~korean  @brief kw_i2c_txn.st는 클래스 코어가 쓰는 교환 상태다.
 */
#define KW_I2C_TST_IDLE 0u          /**<
     * \~english @brief no exchange
     * \~korean  @brief 교환 없음
     */
#define KW_I2C_TST_OPEN 1u
#define KW_I2C_TST_MUTE 2u          /**<
     * \~english @brief the handler gives no more data; its END is still to come
     * \~korean  @brief 핸들러가 데이터를 더 주지 않는다.
     *           END는 아직 오지 않았다.
     */
#define KW_I2C_TST_DEAD 3u          /**<
     * \~english @brief refused, or over for the handler: the rest is refused and nobody is called
     * \~korean  @brief 거부했거나 핸들러가 처리를 마쳤다.
     *           나머지는 거부하며 더는 호출하지 않는다.
     */
#define KW_I2C_TST_HELD 0x80u       /**<
     * \~english @brief besides OPEN: the clock is held
     * \~korean  @brief OPEN 상태에서 클록도 잡고 있다.
     */
/**
 * \~english @brief 1 while another controller has an exchange with a target of ours whose END is still to come, else 0.
 *           Any context.
 * \~korean  @brief 다른 컨트롤러가 우리 타깃과 교환 중이고 아직 END가 오지 않았다면 1, 아니면 0이다.
 *           어느 문맥에서나 호출할 수 있다.
 */
static inline int kw_i2c_target_active(const struct kw_i2c_bus *b)
{
    uint32_t st = b->t.st & ~KW_I2C_TST_HELD;

    return st == KW_I2C_TST_OPEN || st == KW_I2C_TST_MUTE;
}
/**
 * \~english @brief For suspend(), asked under kw_i2c_bus_lock() with bus.irq_lock held: 0: no target is registered: switch the
 *           controller off.
 *           1: every target has KW_I2C_TGT_WAKE and no exchange is open: suspend, but leave the comparison of the address on.
 *           KW_EBUSY: suspend() returns it. Thread.
 * \~korean  @brief suspend()에서 kw_i2c_bus_lock()과 bus.irq_lock을 잡고 확인한다.
 *           0이면 등록된 타깃이 없으므로 컨트롤러를 끈다. 1이면 모든 타깃에 KW_I2C_TGT_WAKE가 있고 열린 교환이 없으므로 주소
 *           비교를 켜 둔 채 절전 상태에 들어간다. KW_EBUSY면 suspend()가 이 값을 반환한다. 스레드에서 호출한다.
 */
int  kw_i2c_target_suspend(const struct kw_device *dev);
#endif
#if KW_CFG_DRIVER_MODULES
/**
 * \~english @brief What a loadable I2C controller driver calls instead of kw_driver_register(): same arguments, results, context.
 * \~korean  @brief 적재형 I2C 컨트롤러 드라이버가 kw_driver_register() 대신 호출한다.
 *           인자, 결과, 호출 문맥은 같다.
 */
int kw_i2c_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

/* ---- controller calls of the class core ----------------------------------------------------------------
 * 클래스 코어가 컨트롤러에 하는 호출 */
/**
 * \~english @brief The operations above through the table of the device, for i2c_core.c and for a probe() of the controller: the
 *           bus lock is held and the arguments are checked.
 *           An optional operation that the driver lacks is KW_ENOTSUP.
 * \~korean  @brief i2c_core.c와 컨트롤러의 probe()에서 장치의 연산 표를 통해 위 연산을 호출한다.
 *           버스 락을 잡았고 인자를 확인한 상태다. 드라이버에 없는 선택 연산은 KW_ENOTSUP을 반환한다.
 */
#ifndef KW_MODULE_BUILD
/**
 * \~english @brief xfer() of the driver.
 *           Thread or boot.
 * \~korean  @brief 드라이버의 xfer().
 *           스레드나 부팅 중에 호출한다.
 */
static inline __attribute__((always_inline)) int kw_i2c_ctlr_xfer(const struct kw_device *dev, uint16_t addr,
                                                                  const struct kw_i2c_msg *msgs, uint32_t num)
{
    return KW_API(dev, struct kw_i2c_ops)->xfer(dev, addr, msgs, num);
}
/**
 * \~english @brief set_speed() of the driver.
 *           Thread or boot.
 * \~korean  @brief 드라이버의 set_speed().
 *           스레드나 부팅 중에 호출한다.
 */
static inline __attribute__((always_inline)) int kw_i2c_ctlr_set_speed(const struct kw_device *dev, uint32_t hz)
{
    return KW_API(dev, struct kw_i2c_ops)->set_speed(dev, hz);
}
/**
 * \~english @brief recover() of the driver, or KW_ENOTSUP.
 *           Thread or boot.
 * \~korean  @brief 드라이버의 recover()를 호출하거나 KW_ENOTSUP을 반환한다.
 *           스레드나 부팅 중에 호출한다.
 */
static inline __attribute__((always_inline)) int kw_i2c_ctlr_recover(const struct kw_device *dev)
{
    const struct kw_i2c_ops *ops = KW_API(dev, struct kw_i2c_ops);

    return ops->recover != NULL ? ops->recover(dev) : KW_ENOTSUP;
}
#if KW_CFG_I2C_TARGET
/**
 * \~english @brief target_set() of the driver: kw_i2c_target_init() was called, so it is there.
 *           Thread.
 * \~korean  @brief 드라이버의 target_set().
 *           kw_i2c_target_init()을 호출했으므로 반드시 있다. 스레드에서 호출한다.
 */
static inline __attribute__((always_inline)) int kw_i2c_ctlr_target_set(const struct kw_device *dev, uint32_t slot,
                                                                        const struct kw_i2c_target *t)
{
    return KW_API(dev, struct kw_i2c_ops)->target_set(dev, slot, t);
}
/**
 * \~english @brief target_resume() of the driver, for a hold that is on.
 *           bus.irq_lock held.
 * \~korean  @brief 드라이버의 target_resume()으로 현재 클록 대기를 푼다.
 *           bus.irq_lock을 잡은 상태다.
 */
static inline __attribute__((always_inline)) void kw_i2c_ctlr_target_resume(const struct kw_device *dev, int verdict)
{
    KW_API(dev, struct kw_i2c_ops)->target_resume(dev, verdict);
}
#endif
#endif

/* ---- the system as controller -------------------------------------------------------------------------
 * 시스템이 컨트롤러일 때 */
/**
 * \~english @brief Runs a transfer of num messages (1 or more) with the 7-bit address addr (0 to 0x7F).
 *           Never repeats one by itself. KW_OK;
 *             KW_EINVAL    addr above 0x7F, no message, a message with a length and no buffer
 *             KW_ENOTSUP   a message of length 0, too long, or too many of them for this controller
 *             KW_ENODEV    nobody has acknowledged the address, or the controller is not ready
 *             KW_EIO       a data byte was not acknowledged; the bytes before it have arrived
 *             KW_EAGAIN    another controller has won the bus: the caller may try again
 *             KW_EBUSY     the bus is not free (also: another controller talks to a target of ours), or a STOP is still owed
 *                          because the clock line was held: kw_i2c_recover()
 *             KW_ETIMEOUT  the hardware did not finish in time (clock line held low)
 *           KW_EISR      the caller may not block Thread or boot.
 * \~korean  @brief 7비트 주소 addr(0~0x7F)로 메시지 num개(1개 이상)를 전송한다.
 *           스스로 재시도하지 않는다. 성공은 KW_OK다. addr가 0x7F를 넘거나 메시지가 없거나 길이는 있는데 버퍼가 없으면
 *           KW_EINVAL이다. 이 컨트롤러가 길이 0인 메시지를 지원하지 않거나 메시지가 너무 길거나 많으면 KW_ENOTSUP이다. 주소에
 *           아무도 ACK하지 않았거나 컨트롤러가 준비되지 않았으면 KW_ENODEV다. 데이터 바이트에 ACK가 없으면 KW_EIO이며 그 앞의
 *           바이트까지는 도착했다. 다른 컨트롤러가 중재에 이기면 KW_EAGAIN이며 호출자가 재시도할 수 있다. 버스가 사용
 *           중이거나(다른 컨트롤러가 우리 타깃과 통신하는 경우 포함) 클록 선이 잡혀 STOP을 아직 보내지 못했으면 KW_EBUSY다.
 *           kw_i2c_recover()를 참고한다. 하드웨어가 제때 끝내지 못하면(클록 선이 low에 머물면) KW_ETIMEOUT, 호출자가 블록할 수
 *           없으면 KW_EISR다. 스레드나 부팅 중에 호출한다.
 */
int kw_i2c_transfer(const struct kw_device *bus, uint16_t addr, const struct kw_i2c_msg *msgs, uint32_t num);
/**
 * \~english @brief Sends one message: len bytes (at most 65535) of buf to addr.
 *           Results as kw_i2c_transfer(); KW_EINVAL also for a larger len. Thread or boot.
 * \~korean  @brief buf의 len바이트(최대 65535)를 addr로 한 메시지에 보낸다.
 *           결과는 kw_i2c_transfer()와 같으며 len이 한도를 넘어도 KW_EINVAL이다. 스레드나 부팅 중에 호출한다.
 */
int kw_i2c_write(const struct kw_device *bus, uint16_t addr, const void *buf, uint32_t len);
/**
 * \~english @brief Receives one message: len bytes (at most 65535) from addr into buf.
 *           Results and contexts as kw_i2c_write().
 * \~korean  @brief addr로부터 len바이트(최대 65535)를 한 메시지로 받아 buf에 넣는다.
 *           결과와 호출 문맥은 kw_i2c_write()와 같다.
 */
int kw_i2c_read(const struct kw_device *bus, uint16_t addr, void *buf, uint32_t len);
/**
 * \~english @brief Sends wlen bytes of wbuf and, after a repeated START, receives rlen bytes into rbuf: the pattern "register
 *           number, then data".
 *           Results and contexts as kw_i2c_write().
 * \~korean  @brief wbuf의 wlen바이트를 보내고 반복 START 뒤에 rlen바이트를 받아 rbuf에 넣는다.
 *           레지스터 번호를 보낸 뒤 데이터를 받는 방식이다. 결과와 호출 문맥은 kw_i2c_write()와 같다.
 */
int kw_i2c_write_read(const struct kw_device *bus, uint16_t addr, const void *wbuf, uint32_t wlen,
                      void *rbuf, uint32_t rlen);
/**
 * \~english @brief Changes the speed of the bus, in Hz, for all devices on it.
 *           KW_OK; KW_EINVAL: below KW_I2C_MIN_HZ or below what the controller can make, and the speed stays; KW_ENODEV; KW_EISR.
 *           Thread.
 * \~korean  @brief 버스의 모든 장치에 적용할 속도(Hz)를 변경한다.
 *           성공은 KW_OK다. KW_I2C_MIN_HZ나 컨트롤러의 최저 속도보다 낮으면 속도를 유지하고 KW_EINVAL을 반환한다. KW_ENODEV,
 *           KW_EISR도 가능하다. 스레드에서 호출한다.
 */
int kw_i2c_set_speed(const struct kw_device *bus, uint32_t hz);
/**
 * \~english @brief Changes the time that a message may take beyond its own bit times: 1 to 60000 milliseconds.
 *           KW_OK; KW_EINVAL; KW_ENODEV; KW_EISR. Thread.
 * \~korean  @brief 메시지의 비트 전송 시간에 추가할 여유 시간을 1~60000 ms로 설정한다.
 *           KW_OK, KW_EINVAL, KW_ENODEV, KW_EISR 중 하나를 반환한다. 스레드에서 호출한다.
 */
int kw_i2c_set_timeout(const struct kw_device *bus, uint32_t ms);
/**
 * \~english @brief Frees a bus whose data line a target holds low, by clocking the target.
 *           KW_OK: the bus is free; KW_ETIMEOUT: it is still held; KW_ENOTSUP: this controller cannot; KW_ENODEV; KW_EISR.
 *           Thread.
 * \~korean  @brief 타깃에 클록을 보내 타깃이 데이터 선을 low로 잡은 버스를 푼다.
 *           풀리면 KW_OK, 여전히 잡혀 있으면 KW_ETIMEOUT, 지원하지 않으면 KW_ENOTSUP이다. KW_ENODEV, KW_EISR도 가능하다.
 *           스레드에서 호출한다.
 */
int kw_i2c_recover(const struct kw_device *bus);
/**
 * \~english @brief Keeps the bus for a sequence of transfers of this thread: nobody else transfers until kw_i2c_unlock().
 *           Calls may be nested. KW_OK; KW_ENODEV or KW_EISR: not locked. The result must be used. Thread.
 * \~korean  @brief 이 스레드의 연속 전송을 위해 버스를 잡는다.
 *           kw_i2c_unlock()까지 다른 사용자는 전송하지 못한다. 중첩 호출할 수 있다. 성공은 KW_OK, KW_ENODEV나 KW_EISR이면 락을
 *           잡지 못했다. 반환값을 반드시 확인한다. 스레드에서 호출한다.
 */
__attribute__((warn_unused_result)) int kw_i2c_lock(const struct kw_device *bus);
/**
 * \~english @brief Releases what kw_i2c_lock() took: once per successful call.
 *           Thread.
 * \~korean  @brief kw_i2c_lock()으로 잡은 락을 성공한 호출마다 한 번씩 푼다.
 *           스레드에서 호출한다.
 */
void kw_i2c_unlock(const struct kw_device *bus);

#if KW_CFG_I2C_TARGET
/* ---- the system as target -------------------------------------------------------------------------------
 * 시스템이 타깃일 때 */
/**
 * \~english @brief The target role does not take the lock of the bus.
 *           While another controller talks to one of our addresses, transfers of our own return KW_EBUSY; one that loses the bus
 *           to a START for our address returns KW_EAGAIN. So a thread that answers a hold must not need the same bus as
 *           controller.
 * \~korean  @brief 타깃 역할에서는 버스 락을 잡지 않는다.
 *           다른 컨트롤러가 우리 주소 중 하나와 통신하는 동안 자체 전송은 KW_EBUSY를 반환한다. 우리 주소로 오는 START에 버스를
 *           내준 전송은 KW_EAGAIN을 반환한다. 따라서 클록 대기에 응답할 스레드가 같은 버스를 컨트롤러로 써야 하는 상황을 만들면
 *           안 된다.
 */

/**
 * \~english @brief Begins to answer to t->addr with t->fn(t->arg, ...).
 *           As long as a target is registered the controller keeps its driver, and it is suspended only as KW_I2C_TGT_WAKE says.
 *           KW_OK;
 *             KW_EINVAL    no handler, an address or mask above 0x7F, an unknown flag
 *             KW_ENOTSUP   the controller has no target role, or lacks what mask or flags ask for
 *             KW_EBUSY     t is registered, or it and another target would answer to one address
 *             KW_ENOMEM    no own address is free (KW_CFG_I2C_TARGET_SLOTS, or the controller has fewer)
 *             KW_ENODEV, KW_EISR
 *           Thread.
 * \~korean  @brief t->addr에 t->fn(t->arg, ...)으로 응답하기 시작한다.
 *           타깃이 등록된 동안 컨트롤러는 드라이버를 유지하고 KW_I2C_TGT_WAKE 규칙에 따라서만 절전 상태에 들어간다. 성공은
 *           KW_OK다. 핸들러가 없거나 주소나 마스크가 0x7F를 넘거나 알 수 없는 플래그가 있으면 KW_EINVAL이다. 타깃 역할이나 mask,
 *           flags가 요구하는 기능이 없으면 KW_ENOTSUP이다. t가 이미 등록됐거나 다른 타깃과 같은 주소에 응답하게 되면 KW_EBUSY다.
 *           남는 자체 주소가 없으면 KW_ENOMEM이다(KW_CFG_I2C_TARGET_SLOTS 또는 그보다 적은 컨트롤러의 한도). KW_ENODEV, KW_EISR도
 *           가능하다. 스레드에서 호출한다.
 */
int kw_i2c_target_register(const struct kw_device *bus, const struct kw_i2c_target *t);
/**
 * \~english @brief Stops answering.
 *           On return the handler is not running and is never called again, none of its buffers is used any more, and a clock
 *           line that was held for it is free; an exchange in progress is refused to its end, without END. KW_OK; KW_ENOENT: t is
 *           not registered here; KW_EISR. Thread, never the handler.
 * \~korean  @brief 응답을 중단한다.
 *           반환 시 핸들러는 실행 중이지 않고 다시 호출되지 않는다. 버퍼는 더 쓰지 않고 잡아 둔 클록 선을 놓는다. 진행 중인
 *           교환은 END 없이 끝까지 거부한다. 성공은 KW_OK, t가 여기 등록되지 않았으면 KW_ENOENT다. KW_EISR도 가능하다.
 *           스레드에서만 호출하며 핸들러에서는 절대 호출하지 않는다.
 */
int kw_i2c_target_unregister(const struct kw_device *bus, const struct kw_i2c_target *t);
/**
 * \~english @brief Answers the hold that got `token`: verdict (KW_I2C_T_ACK or negative), buf and len as the handler would have
 *           returned and set them; buf NULL: the block stays as it is.
 *           KW_OK; KW_ENOENT: that hold is over (answered, timed out, bus error, unregistered) and nothing has changed;
 *           KW_EINVAL: verdict is KW_I2C_T_HOLD, or len is above 65535. Any context but a handler of this controller.
 * \~korean  @brief `token`으로 식별한 클록 대기에 답한다.
 *           핸들러가 반환하고 설정할 값대로 verdict(KW_I2C_T_ACK 또는 음수), buf, len을 준다. buf가 NULL이면 기존 블록을
 *           유지한다. 성공은 KW_OK다. 이미 대기가 끝났다면(응답, 시간 초과, 버스 오류, 등록 해제) 아무것도 바꾸지 않고
 *           KW_ENOENT를 반환한다. verdict가 KW_I2C_T_HOLD이거나 len이 65535를 넘으면 KW_EINVAL이다. 이 컨트롤러의 핸들러를 제외한
 *           모든 문맥에서 호출한다.
 */
int kw_i2c_target_reply(const struct kw_device *bus, uint32_t token, int verdict, void *buf, uint32_t len);
/**
 * \~english @brief Refuses the rest of the exchange that is in progress on t, as kw_i2c_target_unregister() does; t stays
 *           registered.
 *           On return no buffer of the exchange is used any more, and no END comes. KW_OK; KW_ENOENT: there is none. Contexts as
 *           kw_i2c_target_reply().
 * \~korean  @brief kw_i2c_target_unregister()처럼 t에서 진행 중인 교환의 나머지를 거부하되 등록은 유지한다.
 *           반환 후에는 해당 교환의 버퍼를 쓰지 않으며 END도 오지 않는다. 성공은 KW_OK, 진행 중인 교환이 없으면 KW_ENOENT다. 호출
 *           문맥은 kw_i2c_target_reply()와 같다.
 */
int kw_i2c_target_cut(const struct kw_device *bus, const struct kw_i2c_target *t);
/**
 * \~english @brief Copies the counters of the controller to *out.
 *           KW_OK; KW_ENODEV: it never had a driver. Contexts as kw_i2c_target_reply().
 * \~korean  @brief 컨트롤러의 카운터를 *out에 복사한다.
 *           성공은 KW_OK, 드라이버가 한 번도 없었으면 KW_ENODEV다. 호출 문맥은 kw_i2c_target_reply()와 같다.
 */
int kw_i2c_target_get_stats(const struct kw_device *bus, struct kw_i2c_tstat *out);

#if KW_CFG_MODULES && !defined(KW_MODULE_BUILD)
/**
 * \~english @brief For the unload of a module, called by kw_dev_cb_purge(): unregisters every target whose object, handler or
 *           argument lies in [lo, hi), as kw_i2c_target_unregister() does.
 *           Returns their number. Thread.
 * \~korean  @brief 모듈을 내릴 때 kw_dev_cb_purge()가 호출한다.
 *           객체, 핸들러 또는 인자가 [lo, hi)에 있는 모든 타깃을 kw_i2c_target_unregister()처럼 등록 해제하고 그 수를 반환한다.
 *           스레드에서 호출한다.
 */
uint32_t kw_i2c_target_purge(uintptr_t lo, uintptr_t hi);
#endif
#endif

#endif /* KW_DRIVERS_I2C_H / KW_DRIVERS_I2C_H 헤더 가드 */
