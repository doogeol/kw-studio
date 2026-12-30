/**
 * @file
 * \~english @brief Class "flash" (KW_CLASS_FLASH): NOR flash memory.
 *           Read, program and erase by physical address, write protection, status registers, security registers and the unique
 *           ID.
 *
 *           Every call below is one jump to the driver of the device. It takes the lock that protects the chip, checks its
 *           arguments and the state of the device and returns when the chip has finished. The names and numbers of the parts are
 *           in kw/dt-bindings/spi_nor.h.
 *
 *           Context of all calls: thread, or boot (before the scheduler starts, polling). Results that every call may give
 *           besides its own:
 *
 *             KW_ENODEV    the device is not ready
 *             KW_ENOTSUP   this chip, this controller or this build of the driver cannot do it
 *             KW_EGUARD    the last check in front of the chip has stopped a command, or has done so before for any storage of
 *                          the system: then nothing is written until the next reset (kw/guard.h), neither to the array nor to
 *                          what a status register keeps without power; a volatile protection can still be changed. No mistake of
 *                          the caller
 *             KW_ETIMEOUT  the chip stayed busy longer than its data sheet allows. The next call asks the chip first and gives
 *                          the same result, without touching the data, as long as it is still busy
 *             other        an error of the bus controller, unchanged
 * \~korean  @brief NOR 플래시 메모리 클래스 "flash"(KW_CLASS_FLASH).
 *           물리 주소로 읽기, 기록, 지우기를 하고 쓰기 보호, 상태 레지스터, 보안 레지스터와 고유 ID를 다룬다. 아래 함수를
 *           호출하면 장치 드라이버로 한 번 분기한다. 드라이버는 칩을 보호하는 락을 잡고 인자와 장치 상태를 확인한 뒤 칩이 작업을
 *           마치면 반환한다. 부품 이름과 번호는 kw/dt-bindings/spi_nor.h에 있다. 모두 스레드 또는 부팅 중(스케줄러 시작 전,
 *           폴링)에 호출한다. 함수별 결과 외에 다음 결과도 나올 수 있다. KW_ENODEV면 장치가 준비되지 않았다. KW_ENOTSUP이면 이
 *           칩, 컨트롤러 또는 드라이버 빌드가 지원하지 않는다. KW_EGUARD면 칩 직전의 마지막 검사에서 명령을 막았거나 이전에
 *           시스템의 어느 저장 장치에서든 그런 일이 있었다. 다음 리셋까지(kw/guard.h) 메모리 배열과 전원이 꺼져도 유지되는 상태
 *           레지스터 값에 쓰지 않는다. 휘발성 보호 설정은 계속 바꿀 수 있다. 호출자 실수는 아니다. KW_ETIMEOUT이면 칩이
 *           데이터시트의 허용 시간보다 오래 busy였다. 다음 호출 때 먼저 칩에 확인하며 여전히 busy면 데이터를 건드리지 않고 같은
 *           결과를 반환한다. 그 밖의 값은 버스 컨트롤러의 오류를 그대로 전달한 것이다.
 */
#ifndef KW_DRIVERS_FLASH_H
#define KW_DRIVERS_FLASH_H

#include <kw/device.h>
#include <kw/linker.h>
#include <kw/drivers/spi.h>
#include <kw/drivers/storage.h>

/**
 * \~english @brief A range of the chip in bytes.
 *           len 0: nothing.
 * \~korean  @brief 바이트 단위의 칩 영역.
 *           len이 0이면 빈 영역이다.
 */
struct kw_flash_range {
    uint32_t off;                   /**<
         * \~english @brief physical address of the first byte
         * \~korean  @brief 첫 바이트의 물리 주소
         */
    uint32_t len;                   /**<
         * \~english @brief bytes
         * \~korean  @brief 바이트 수
         */
};

/**
 * \~english @brief What the chip is and can do: 24 bytes.
 *           From the table of the driver and from the start of the device: no bus traffic.
 * \~korean  @brief 칩 종류와 기능.
 *           24바이트다. 드라이버 표와 장치 시작 때 얻은 정보를 사용하므로 버스 통신이 없다.
 */
struct kw_flash_info {
    uint32_t size;                  /**<
         * \~english @brief bytes
         * \~korean  @brief 바이트 수
         */
    uint32_t caps;                  /**<
         * \~english @brief KW_FLASH_CAP_*
         * \~korean  @brief KW_FLASH_CAP_* 기능 비트
         */
    uint8_t  id[3];                 /**<
         * \~english @brief JEDEC ID: maker, type, capacity
         * \~korean  @brief JEDEC ID는 제조사, 종류, 용량 순이다.
         */
    uint8_t  part;                  /**<
         * \~english @brief KW_NOR_* of the entry in use; 0: none, an unknown chip
         * \~korean  @brief 사용 중인 항목의 KW_NOR_* 값.
         *           0은 항목이 없는 미확인 칩이다.
         */
    uint8_t  lines_rd, lines_wr;    /**<
         * \~english @brief data lines in use for reading and for programming: 1, 2 or 4
         * \~korean  @brief 읽기와 기록에 쓰는 데이터 선 수(1, 2 또는 4)
         */
    uint8_t  sec_count;             /**<
         * \~english @brief security registers (OTP areas); 0: none
         * \~korean  @brief 보안 레지스터(OTP 영역) 수.
         *           0이면 없다.
         */
    uint8_t  uid_len;               /**<
         * \~english @brief bytes of the unique ID: 0, 8 or 16
         * \~korean  @brief 고유 ID의 바이트 수(0, 8 또는 16)
         */
    uint16_t sec_size;              /**<
         * \~english @brief bytes of one security register: 256 to 1024; 0 without one
         * \~korean  @brief 보안 레지스터 하나의 바이트 수(256~1024).
         *           없으면 0이다.
         */
    uint16_t erase_min;             /**<
         * \~english @brief smallest erase, and the alignment of kw_flash_erase(): 4096, or 256 with KW_FLASH_CAP_ERASE_PAGE
         * \~korean  @brief 최소 지우기 단위이자 kw_flash_erase()의 정렬 기준.
         *           4096이며 KW_FLASH_CAP_ERASE_PAGE가 있으면 256이다.
         */
    uint16_t ms_erase_4k;           /**<
         * \~english @brief longest time of a 4 KiB erase command in milliseconds,
         * \~korean  @brief 4 KiB 지우기 명령의 최대 시간(ms)
         */
    uint16_t ms_erase_64k;          /**<
         * \~english @brief and of a 64 KiB one: as long may another user of the same chip have to wait
         * \~korean  @brief 64 KiB 지우기 명령의 최대 시간.
         *           같은 칩의 다른 사용자는 이만큼 기다려야 할 수 있다.
         */
};
/**
 * \~english @brief Bits of kw_flash_info.caps.
 * \~korean  @brief kw_flash_info.caps의 비트
 */
#define KW_FLASH_CAP_ERASE_32K     0x0001u  /**<
     * \~english @brief erase command for 32 KiB
     * \~korean  @brief 32 KiB 지우기 명령
     */
#define KW_FLASH_CAP_ERASE_64K     0x0002u  /**<
     * \~english @brief erase command for 64 KiB
     * \~korean  @brief 64 KiB 지우기 명령
     */
#define KW_FLASH_CAP_ERASE_PAGE    0x0004u  /**<
     * \~english @brief erase command for 256 bytes (Puya P25Q)
     * \~korean  @brief 256바이트 지우기 명령(Puya P25Q)
     */
#define KW_FLASH_CAP_QUAD          0x0008u  /**<
     * \~english @brief the chip has commands on four lines; lines_rd and lines_wr: whether they are used
     * \~korean  @brief 칩이 4선 명령을 지원한다.
     *           실제 사용 여부는 lines_rd와 lines_wr에 있다.
     */
#define KW_FLASH_CAP_PROT          0x0010u  /**<
     * \~english @brief a range can be write-protected (block protection bits)
     * \~korean  @brief 범위를 지정해 쓰기를 막을 수 있다(블록 보호 비트).
     */
#define KW_FLASH_CAP_PROT_VOLATILE 0x0020u  /**<
     * \~english @brief ...
     *           also until the next reset or power-off, without wear
     * \~korean  @brief 마모 없이 다음 리셋이나 전원 차단까지만 보호할 수도 있다.
     */
#define KW_FLASH_CAP_UNITS         0x0040u  /**<
     * \~english @brief individual locks: 4 KiB units in the first and last 64 KiB, 64 KiB units between
     * \~korean  @brief 개별 잠금.
     *           처음과 끝의 64 KiB는 4 KiB 단위, 그 사이는 64 KiB 단위다.
     */
#define KW_FLASH_CAP_UNITS_ONEWAY  0x0080u  /**<
     * \~english @brief ...
     *           after a switch that cannot be taken back (Macronix): KW_FLASH_SEAL_UNITS
     * \~korean  @brief 되돌릴 수 없는 전환 뒤에 쓸 수 있다(Macronix).
     *           KW_FLASH_SEAL_UNITS 참고
     */
#define KW_FLASH_CAP_BOTTOM_ONEWAY 0x0100u  /**<
     * \~english @brief a range that starts at 0 needs a switch that cannot be taken back (Macronix): KW_FLASH_SEAL_BOTTOM
     * \~korean  @brief 주소 0부터 시작하는 범위에는 되돌릴 수 없는 전환이 필요하다(Macronix).
     *           KW_FLASH_SEAL_BOTTOM 참고
     */
#define KW_FLASH_CAP_FAIL_BITS     0x0200u  /**<
     * \~english @brief the chip reports a program or erase that failed; the driver asks after each
     * \~korean  @brief 기록이나 지우기가 실패하면 칩이 알린다.
     *           드라이버가 매번 확인한다.
     */
#define KW_FLASH_CAP_SEC           0x0400u  /**<
     * \~english @brief security registers
     * \~korean  @brief 보안 레지스터
     */
#define KW_FLASH_CAP_SEC_ERASE     0x0800u  /**<
     * \~english @brief ...
     *           that can be erased (not: the OTP area of Macronix)
     * \~korean  @brief 지울 수 있는 보안 레지스터(Macronix OTP 영역은 제외)
     */
#define KW_FLASH_CAP_SEAL_POWER    0x1000u  /**<
     * \~english @brief the status registers can be locked until power-off (GD25Q64H: until a reset of the chip)
     * \~korean  @brief 전원을 끌 때까지 상태 레지스터를 잠글 수 있다(GD25Q64H는 칩 리셋까지).
     */
#define KW_FLASH_CAP_SEAL_PERM     0x2000u  /**<
     * \~english @brief ...
     *           and for ever
     * \~korean  @brief 영구 잠금도 가능하다.
     */
#define KW_FLASH_CAP_AMBIGUOUS     0x4000u  /**<
     * \~english @brief several parts share this ID and the devicetree names none: what they have in common is offered, and no
     *           permanent lock
     * \~korean  @brief 여러 부품이 이 ID를 공유하며 devicetree에 부품명이 없다.
     *           공통 기능만 제공하며 영구 잠금은 허용하지 않는다.
     */
#define KW_FLASH_CAP_UNKNOWN       0x8000u  /**<
     * \~english @brief a chip without an entry: read, program and 4 KiB erase on one line only
     * \~korean  @brief 표에 없는 칩.
     *           한 선으로 읽기, 기록, 4 KiB 지우기만 지원한다.
     */
#define KW_FLASH_CAP_SIZE_DOUBT    0x10000u /**<
     * \~english @brief the ID of the chip and its own table (SFDP) tell different sizes: `size` is the smaller one, the device is
     *           read-only, and protection and locks are refused
     * \~korean  @brief 칩 ID와 칩 자체 표(SFDP)의 용량이 다르다.
     *           `size`는 작은 쪽을 쓰고 장치는 읽기 전용이며 보호 설정과 잠금을 거부한다.
     */

/**
 * \~english @brief The write protection in force: 20 bytes.
 * \~korean  @brief 현재 적용된 쓰기 보호 설정.
 *           20바이트다.
 */
struct kw_flash_prot {
    struct kw_flash_range ask;      /**<
         * \~english @brief in: a range to ask about; len 0: no question
         * \~korean  @brief 입력할 조회 범위.
         *           len이 0이면 조회하지 않는다.
         */
    struct kw_flash_range range;    /**<
         * \~english @brief out: the range that the block protection bits protect, len 0: none; 0, 0 with individual locks
         * \~korean  @brief 출력할 블록 보호 비트의 보호 범위.
         *           len이 0이면 보호 영역이 없다. 개별 잠금 방식이면 0, 0이다.
         */
    uint8_t scheme;                 /**<
         * \~english @brief out: KW_FLASH_SCHEME_*
         * \~korean  @brief 출력값은 KW_FLASH_SCHEME_* 중 하나다.
         */
    uint8_t hit;                    /**<
         * \~english @brief out: 1 if at least one byte of `ask` is write-protected now, by either scheme, else 0
         * \~korean  @brief 출력값.
         *           어느 방식이든 현재 `ask`의 한 바이트 이상이 쓰기 보호되어 있으면 1, 아니면 0이다.
         */
    uint8_t sr_lock;                /**<
         * \~english @brief out: KW_FLASH_SR_*
         * \~korean  @brief 출력값은 KW_FLASH_SR_* 중 하나다.
         */
    uint8_t sec_locked;             /**<
         * \~english @brief out: bit n = 1: security register n is read-only for ever
         * \~korean  @brief 출력값의 비트 n이 1이면 보안 레지스터 n은 영구적으로 읽기 전용이다.
         */
};
/**
 * \~english @brief kw_flash_prot.scheme: one range at an end of the chip, or a lock per unit.
 * \~korean  @brief kw_flash_prot.scheme은 칩 한쪽 끝의 연속 범위 보호 또는 단위별 잠금이다.
 */
#define KW_FLASH_SCHEME_RANGE      0u
#define KW_FLASH_SCHEME_UNITS      1u
/**
 * \~english @brief kw_flash_prot.sr_lock: who may change the status registers, and with them the protected range.
 * \~korean  @brief kw_flash_prot.sr_lock은 상태 레지스터와 그에 따른 보호 범위를 누가 바꿀 수 있는지 나타낸다.
 */
#define KW_FLASH_SR_OPEN           0u       /**<
     * \~english @brief everybody
     * \~korean  @brief 누구나 가능
     */
#define KW_FLASH_SR_PIN            1u       /**<
     * \~english @brief the pin WP# of the chip decides (never while four lines are enabled)
     * \~korean  @brief 칩의 WP# 핀으로 결정한다(4선을 활성화한 동안은 제외).
     */
#define KW_FLASH_SR_POWER          2u       /**<
     * \~english @brief nobody until power-off
     * \~korean  @brief 전원을 끌 때까지 누구도 변경할 수 없음
     */
#define KW_FLASH_SR_PERM           3u       /**<
     * \~english @brief nobody, for ever
     * \~korean  @brief 영구적으로 누구도 변경할 수 없음
     */

/**
 * \~english @brief `how` of kw_flash_protect(): exactly one of the first two, and at most one of the others.
 * \~korean  @brief kw_flash_protect()의 `how`.
 *           처음 두 값 중 정확히 하나와 나머지 중 최대 하나를 고른다.
 */
#define KW_FLASH_PROT_VOLATILE     0x01u    /**<
     * \~english @brief until the next reset or power-off of the chip; the stored setting returns then
     * \~korean  @brief 다음 칩 리셋이나 전원 차단까지만 적용한다.
     *           그 뒤에는 저장된 설정으로 돌아간다.
     */
#define KW_FLASH_PROT_STORED       0x02u    /**<
     * \~english @brief kept without power.
     *           One or two status writes of 12 to 50 ms, which wear the chip: done only if the stored value differs
     * \~korean  @brief 전원을 꺼도 유지한다.
     *           상태 쓰기는 한두 번, 각각 12~50 ms 걸리며 칩을 마모시키므로 저장된 값과 다를 때만 한다.
     */
#define KW_FLASH_PROT_ADD          0x04u    /**<
     * \~english @brief individual locks: protect the units of the range in addition
     * \~korean  @brief 개별 잠금에서 이 범위의 단위들을 추가로 보호한다.
     */
#define KW_FLASH_PROT_REMOVE       0x08u    /**<
     * \~english @brief individual locks: open the units of the range, leave the others
     * \~korean  @brief 개별 잠금에서 이 범위의 단위만 열고 나머지는 그대로 둔다.
     */
#define KW_FLASH_PROT_SCHEME_UNITS 0x10u    /**<
     * \~english @brief switch to individual locks; the range is not used.
     *           After power-up all units are locked
     * \~korean  @brief 개별 잠금으로 전환한다.
     *           범위는 쓰지 않는다. 전원을 켜면 모든 단위가 잠긴다.
     */
#define KW_FLASH_PROT_SCHEME_RANGE 0x20u    /**<
     * \~english @brief switch back to the block protection bits; the range is not used
     * \~korean  @brief 블록 보호 비트 방식으로 되돌린다.
     *           범위는 쓰지 않는다.
     */

/**
 * \~english @brief `what` of kw_flash_seal().
 * \~korean  @brief kw_flash_seal()의 `what` 값
 */
#define KW_FLASH_SEAL_SR_POWER     1u       /**<
     * \~english @brief status registers read-only until power-off: the protected range freezes.
     *           The registers are stored as they are in force, a volatile range included: it is there again after the power-off,
     *           and can be changed then
     * \~korean  @brief 전원을 끌 때까지 상태 레지스터가 읽기 전용이 되어 보호 범위도 고정된다.
     *           휘발성 범위까지 현재 적용된 대로 레지스터에 저장하므로 전원을 껐다 켜도 같은 범위가 돌아오고 그때는 바꿀 수 있다.
     */
#define KW_FLASH_SEAL_SR_PERM      2u       /**<
     * \~english @brief the same FOR EVER
     * \~korean  @brief 같은 설정을 영구 적용한다.
     */
#define KW_FLASH_SEAL_UNITS        3u       /**<
     * \~english @brief KW_FLASH_CAP_UNITS_ONEWAY: individual locks FOR EVER
     * \~korean  @brief KW_FLASH_CAP_UNITS_ONEWAY가 있으면 개별 잠금 방식으로 영구 고정한다.
     */
#define KW_FLASH_SEAL_BOTTOM       4u       /**<
     * \~english @brief KW_FLASH_CAP_BOTTOM_ONEWAY: ranges count from address 0 FOR EVER
     * \~korean  @brief KW_FLASH_CAP_BOTTOM_ONEWAY가 있으면 범위의 시작을 주소 0으로 영구 고정한다.
     */
#define KW_FLASH_SEAL_SEC(n)       (0x10u + (n))    /**<
     * \~english @brief security register n read-only FOR EVER (one OTP area: n = 0)
     * \~korean  @brief 보안 레지스터 n을 영구적으로 읽기 전용으로 만든다(OTP 영역이 하나면 n = 0).
     */
/**
 * \~english @brief `key` of kw_flash_seal(): says that this very lock is meant.
 * \~korean  @brief kw_flash_seal()의 `key`.
 *           바로 이 잠금을 의도했음을 확인한다.
 */
#define KW_FLASH_SEAL_KEY(what)    (0x5EA1C0DEu ^ ((what) * 0x01010101u))
/**
 * \~english @brief The key that seals although the lock freezes the protection of a boot slot and so ends updates.
 * \~korean  @brief 부트 slot의 보호가 고정되어 업데이트가 불가능해져도 잠그겠다는 키
 */
#define KW_FLASH_SEAL_KEY_SLOTS(what) (KW_FLASH_SEAL_KEY(what) ^ 0x00B00700u)

/**
 * \~english @brief `key` of kw_flash_sec_unlock(): says that this very register is meant.
 *           Not a secret.
 * \~korean  @brief kw_flash_sec_unlock()의 `key`.
 *           바로 이 레지스터를 열겠다는 뜻이며 비밀값은 아니다.
 */
#define KW_FLASH_SEC_KEY(reg)      (0x5EC0F1A5u ^ ((reg) * 0x01010101u))

/**
 * \~english @brief One command that the class does not know: 16 bytes.
 *           The driver works on a copy, so another thread of the caller cannot change a command between its check and its use.
 * \~korean  @brief 클래스에 정의되지 않은 명령 하나.
 *           16바이트다. 검사 후 실행 전까지 호출자의 다른 스레드가 명령을 바꾸지 못하게 드라이버는 복사본을 쓴다.
 */
struct kw_flash_cmd {
    uint8_t  opcode;
    uint8_t  addr_len;              /**<
         * \~english @brief address bytes: 0, 3 or 4
         * \~korean  @brief 주소 바이트 수(0, 3 또는 4)
         */
    uint8_t  dummy;                 /**<
         * \~english @brief clocks between address and data
         * \~korean  @brief 주소와 데이터 사이의 클록 수
         */
    uint8_t  flags;                 /**<
         * \~english @brief KW_SPI_MEM_* of kw/drivers/spi.h, KW_FLASH_CMD_WREN
         * \~korean  @brief kw/drivers/spi.h의 KW_SPI_MEM_* 값과 KW_FLASH_CMD_WREN
         */
    uint32_t addr;
    void    *data;                  /**<
         * \~english @brief read into, or with KW_SPI_MEM_OUT sent from
         * \~korean  @brief 읽은 데이터를 담는 버퍼.
         *           KW_SPI_MEM_OUT이면 여기서 보낸다.
         */
    uint32_t len;                   /**<
         * \~english @brief bytes of data
         * \~korean  @brief 데이터 바이트 수
         */
};
#define KW_FLASH_CMD_WREN          0x80u    /**<
     * \~english @brief in flags: send write enable first and wait afterwards until the chip is ready, at most ms_erase_64k.
     *           KW_EPERM on a read-only device
     * \~korean  @brief flags에 설정하면 먼저 쓰기 허용 명령을 보내고 명령 후 칩이 준비될 때까지 최대 ms_erase_64k만큼 기다린다.
     *           읽기 전용 장치에서는 KW_EPERM이다.
     */
#define KW_FLASH_SREG_VOLATILE     0x100u   /**<
     * \~english @brief in `reg` of kw_flash_sreg(): change the register until the next reset only
     * \~korean  @brief kw_flash_sreg()의 `reg`에 지정하면 다음 리셋까지만 레지스터를 변경한다.
     */

/**
 * \~english @brief Operations of a flash driver.
 *           The mandatory ones come first: "mandatory-ops": 3 in classes.json. New operations are appended; none is ever removed,
 *           moved or made to depend on an option. Contracts: the functions of the same names below. All: thread or boot.
 * \~korean  @brief 플래시 드라이버의 연산.
 *           필수 연산을 앞에 둔다(classes.json의 "mandatory-ops"는 3). 새 연산은 뒤에 붙이며 기존 연산을 없애거나 옮기거나 옵션에
 *           종속시키지 않는다. 규약은 아래 같은 이름의 함수에 있다. 모두 스레드나 부팅 중에 호출한다.
 */
struct kw_flash_ops {
    int (*read)(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len);
    int (*geometry)(const struct kw_device *dev, struct kw_storage_geometry *g);
    int (*info)(const struct kw_device *dev, struct kw_flash_info *fi);
    int (*write)(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len);     /**<
         * \~english @brief this and all below: optional
         * \~korean  @brief 여기부터 아래까지 모두 선택 사항
         */
    int (*erase)(const struct kw_device *dev, uint32_t off, uint32_t len);
    int (*protect)(const struct kw_device *dev, struct kw_flash_range *r, uint32_t how);
    int (*protection)(const struct kw_device *dev, struct kw_flash_prot *p);
    int (*sreg)(const struct kw_device *dev, uint32_t reg, uint32_t mask_val, uint8_t *now);
    int (*seal)(const struct kw_device *dev, uint32_t what, uint32_t key);
    int (*sec_read)(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len);
    int (*sec_write)(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len);
    int (*sec_erase)(const struct kw_device *dev, uint32_t off, uint32_t len);
    int (*uid)(const struct kw_device *dev, uint8_t *buf, uint32_t len);
    int (*cmd)(const struct kw_device *dev, const struct kw_flash_cmd *c);
    int (*sec_unlock)(const struct kw_device *dev, uint32_t reg, uint32_t key);
};

/* ---- the array ------------------------------------------------------------------------------------
 * 플래시 메모리 배열 */
/**
 * \~english @brief Reads `len` bytes at the physical address `off` into buf (any alignment) in one chip-select cycle.
 *           KW_OK; KW_EINVAL: beyond the end of the chip, len 0, buf NULL or inside the running firmware (kw_guard_dest(), here
 *           and below for every read).
 * \~korean  @brief 칩 선택 주기 한 번에 물리 주소 `off`에서 `len`바이트를 읽어 buf에 넣는다.
 *           정렬 제한은 없다. 성공은 KW_OK다. 칩 끝을 넘거나 len이 0이거나 buf가 NULL 또는 실행 중인 펌웨어 내부라면
 *           KW_EINVAL이다. 여기와 아래의 모든 읽기에는 kw_guard_dest()를 적용한다.
 */
KW_THIN int kw_flash_read(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len);
/**
 * \~english @brief Size and rules for the partition layer: unit 1, count = bytes, erase_units 4096, KW_STORAGE_F_AND_WRITE and,
 *           on a read-only device, KW_STORAGE_F_READ_ONLY.
 *           KW_OK.
 * \~korean  @brief 파티션 계층에 크기와 규칙을 알려 준다.
 *           unit은 1, count는 바이트 수, erase_units는 4096이다. KW_STORAGE_F_AND_WRITE를 설정하고 읽기 전용 장치에는
 *           KW_STORAGE_F_READ_ONLY도 설정한다. KW_OK를 반환한다.
 */
KW_THIN int kw_flash_geometry(const struct kw_device *dev, struct kw_storage_geometry *g);
/**
 * \~english @brief What this chip is and can do.
 *           KW_OK.
 * \~korean  @brief 이 칩의 종류와 기능을 알려 준다.
 *           KW_OK를 반환한다.
 */
KW_THIN int kw_flash_info(const struct kw_device *dev, struct kw_flash_info *fi);
/**
 * \~english @brief Programs `len` bytes of buf at `off`; any address, any length.
 *           Nothing is erased: each bit ends as old AND new. KW_OK; KW_EINVAL as for read; KW_EPROT: a byte of the range is
 *           write-protected; nothing was sent for that piece of at most 4 KiB, earlier pieces stay written; KW_EIO: the chip
 *           refused the write enable or reported a failure; KW_EPERM: read-only device, or KW_FLASH_CAP_SIZE_DOUBT, or the range
 *           meets a boot slot or another partition that is closed for writing (kw_guard_open(), kw/guard.h); nothing was sent.
 *           Other partitions do not matter here: every address of the chip can be reached.
 * \~korean  @brief buf에서 `len`바이트를 가져와 `off`부터 기록한다.
 *           주소와 길이에 제한이 없다. 지우지 않으므로 각 비트는 기존 값과 새 값의 AND 결과가 된다. 성공은 KW_OK, KW_EINVAL은
 *           읽기와 같다. 범위 안에 쓰기 보호된 바이트가 있으면 KW_EPROT다. 해당 조각(최대 4 KiB)은 아무것도 보내지 않았으며 이전
 *           조각은 기록된 채 남는다. 칩이 쓰기 허용을 거부하거나 실패를 보고하면 KW_EIO다. 읽기 전용 장치,
 *           KW_FLASH_CAP_SIZE_DOUBT, 부트 slot이나 다른 쓰기 금지 파티션과 겹치는 범위(kw_guard_open(), kw/guard.h)에는 아무것도
 *           보내지 않고 KW_EPERM을 반환한다. 그 밖의 파티션은 상관없다. 칩의 모든 주소에 접근할 수 있다.
 */
KW_THIN int kw_flash_write(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len);
/**
 * \~english @brief Erases `len` bytes at `off`, both multiples of kw_flash_info.erase_min, with the largest command that fits at
 *           each address.
 *           While the chip works the bus is free: other chips and devices on it go on. Another caller for the same chip waits for
 *           the command that runs, and comes before the next one; he gives up with KW_ETIMEOUT after ten times the longest time
 *           of the chip. A thread that is killed while it sleeps between two looks at the chip leaves nothing locked. One that is
 *           killed at another moment takes the lock of the bus with it, as with every mutex (kw_thread_abort()): stop such a
 *           thread, do not kill it. Before the scheduler starts the bus is held. Results as kw_flash_write(). Both calls ask for
 *           the permission again whenever the bus was free: KW_EPERM, KW_EINVAL or KW_EGUARD in the middle of a long range means
 *           that the area was closed, another chip was found by a resume or a guard has tripped meanwhile. What was done stays
 *           done.
 * \~korean  @brief `off`부터 `len`바이트를 지운다.
 *           두 값은 모두 kw_flash_info.erase_min의 배수다. 각 주소에 맞는 가장 큰 명령을 쓴다. 칩이 작업하는 동안 버스를 놓으므로
 *           같은 버스의 다른 칩과 장치는 계속 동작한다. 같은 칩을 쓰려는 다른 호출자는 현재 명령이 끝나기를 기다린 뒤 다음 명령에
 *           앞서 실행한다. 칩의 최대 시간의 열 배를 기다리면 KW_ETIMEOUT으로 포기한다. 칩 상태를 두 번 확인하는 사이에 잠든
 *           스레드를 강제 종료해도 락이 남지 않는다. 다른 시점에 강제 종료하면 다른 mutex와 마찬가지로 버스 락이 풀리지
 *           않는다(kw_thread_abort()). 그런 스레드는 강제 종료하지 말고 정지시킨다. 스케줄러 시작 전에는 버스를 계속 잡는다.
 *           반환값은 kw_flash_write()와 같다. 두 함수 모두 버스를 놓았다가 다시 쓸 때마다 권한을 재검사한다. 긴 범위를 처리하는
 *           도중 KW_EPERM, KW_EINVAL, KW_EGUARD가 나오면 그사이 영역이 닫혔거나 resume에서 다른 칩을 찾았거나 보호 장치가 발동한
 *           것이다. 이미 끝낸 작업은 그대로 남는다.
 */
KW_THIN int kw_flash_erase(const struct kw_device *dev, uint32_t off, uint32_t len);

/* ---- write protection -----------------------------------------------------------------------------
 * 쓰기 보호 */
/**
 * \~english @brief Makes *r the write-protected range; len 0 opens everything.
 *           how: KW_FLASH_PROT_*.
 *             KW_OK        exactly *r is protected, read back from the chip
 *             KW_ERANGE    the chip cannot protect exactly *r. Nothing was written, and *r now holds the smallest range it can
 *                          protect that contains the wanted one
 *             KW_EINVAL    beyond the end of the chip, `how` malformed, or r NULL without a change of the scheme
 *             KW_ENOTSUP   no protection, no volatile form, STORED for individual locks, ADD or REMOVE without them, no such
 *                          scheme
 *             KW_EPROT     the status registers are locked
 *             KW_EIO       two reads of the registers differ, the read-back shows something else, the chip did not take the write
 *                          enable, or a bit that can be set once only reads other than the driver remembers. What is in force is
 *                          not known: call again, with the same range or another one. Until a call succeeds the data of some
 *                          chips go over one line only (kw_flash_info.lines_rd)
 *           KW_EPERM     possible only after kw_flash_seal() (individual locks, or a range from address 0, of Macronix), or
 *                        KW_FLASH_CAP_SIZE_DOUBT; *r unchanged With individual locks every range on the grid of the units is
 *                        exact. The setting belongs to the chip, not to the caller: there is one range for all users, and while
 *                        it is open it is open for all. Allowed on a read-only device. A resume starts the chip anew: then the
 *                        stored setting and kw,protect-at-start are in force, not an earlier volatile one.
 * \~korean  @brief *r 범위에 쓰기 보호를 설정한다.
 *           len이 0이면 모두 연다. how는 KW_FLASH_PROT_* 값이다. KW_OK면 정확히 *r 범위가 보호된 것을 칩에서 다시 읽어 확인했다.
 *           KW_ERANGE면 칩이 *r에 정확히 맞춰 보호할 수 없다. 아무것도 쓰지 않았고 *r에는 요청 범위를 포함하면서 보호할 수 있는
 *           가장 작은 범위를 돌려준다. 칩 끝을 넘었거나 `how`의 형식이 잘못됐거나 방식 전환 없이 r이 NULL이면 KW_EINVAL이다. 보호
 *           미지원, 휘발성 설정 미지원, 개별 잠금에서 STORED 사용, 개별 잠금 없이 ADD나 REMOVE 사용, 없는 방식 지정은
 *           KW_ENOTSUP이다. 상태 레지스터가 잠겼으면 KW_EPROT다. 레지스터를 두 번 읽은 값이 다르거나 다시 읽은 값이 설정과
 *           다르거나 칩이 쓰기 허용을 받지 않았거나 한 번만 설정할 수 있는 비트가 드라이버가 기억하는 값과 다르면 KW_EIO다. 현재
 *           설정을 알 수 없으므로 같은 범위나 다른 범위로 다시 호출한다. 일부 칩은 호출이 성공할 때까지 한 선으로만 데이터를
 *           보낸다(kw_flash_info.lines_rd). KW_EPERM은 kw_flash_seal() 이후(Macronix의 개별 잠금 또는 주소 0부터의 범위)이거나
 *           KW_FLASH_CAP_SIZE_DOUBT일 때만 가능하다. *r은 바뀌지 않는다. 개별 잠금은 단위 경계에 맞춘 모든 범위를 정확히
 *           보호한다. 설정은 호출자가 아닌 칩에 속한다. 모든 사용자가 범위 하나를 공유하며 열려 있을 때는 누구에게나 열려 있다.
 *           읽기 전용 장치에도 허용한다. resume은 칩을 다시 시작하므로 이전 휘발성 설정은 사라지고 저장된 설정과
 *           kw,protect-at-start가 적용된다.
 */
KW_THIN int kw_flash_protect(const struct kw_device *dev, struct kw_flash_range *r, uint32_t how);
/**
 * \~english @brief Reads the protection back from the chip, never from memory, and answers the question in p->ask.
 *           KW_OK; KW_EINVAL: p NULL, or p->ask beyond the end of the chip; KW_ENOTSUP: also with KW_FLASH_CAP_SIZE_DOUBT, the
 *           ranges count from the true size.
 * \~korean  @brief 메모리를 사용하지 않고 칩에서 보호 설정을 다시 읽어 p->ask의 질의에 답한다.
 *           성공은 KW_OK다. p가 NULL이거나 p->ask가 칩 끝을 넘으면 KW_EINVAL이다. 범위는 실제 용량을 기준으로 하므로
 *           KW_FLASH_CAP_SIZE_DOUBT일 때도 KW_ENOTSUP이다.
 */
KW_THIN int kw_flash_protection(const struct kw_device *dev, struct kw_flash_prot *p);
/**
 * \~english @brief A status register of the chip, for what the class does not cover, such as the drive strength.
 *             reg        1: read by 05h; 2: by 35h (Macronix: the configuration register, 15h); 3: the third one of the maker
 *                        (15h; MX25R: the second byte of 15h). Or-ed KW_FLASH_SREG_VOLATILE: the change is lost at the next reset
 *             mask_val   (mask << 8) | value. mask 0: only read; else change the bits of the mask and read back
 *           now        receives the value at the end KW_OK; KW_EINVAL: no such number, value bits outside the mask, now NULL;
 *                      KW_EPERM: the mask holds a bit that only the other calls may change or on which the commands of the driver
 *                      depend (lock bits, quad enable, scheme, dummy clocks, page size, reserved bits), or any change with
 *                      KW_FLASH_CAP_SIZE_DOUBT; KW_ENOTSUP: no such register or no volatile form; KW_EPROT: locked; KW_EIO: the
 *                      read-back differs, or a bit that can be set once only reads other than the driver remembers.
 * \~korean  @brief 구동 강도처럼 클래스에서 다루지 않는 설정을 위한 칩 상태 레지스터다.
 *           reg가 1이면 05h, 2면 35h(Macronix는 설정 레지스터 15h), 3이면 제조사의 세 번째 레지스터(15h, MX25R은 15h의 두 번째
 *           바이트)로 읽는다. KW_FLASH_SREG_VOLATILE을 OR하면 다음 리셋 때 변경이 사라진다. mask_val은 (mask << 8) | value다.
 *           mask가 0이면 읽기만 하고 아니면 마스크의 비트를 바꾼 뒤 다시 읽는다. 마지막 값은 now에 돌려준다. 성공은 KW_OK다. 없는
 *           번호, 마스크 밖의 value 비트, NULL인 now는 KW_EINVAL이다. 다른 함수만 바꿀 수 있거나 드라이버 명령에 영향을 주는
 *           비트(잠금 비트, 쿼드 활성화, 방식, 더미 클록, 페이지 크기, 예약 비트)가 마스크에 있거나 KW_FLASH_CAP_SIZE_DOUBT
 *           상태에서 변경을 시도하면 KW_EPERM이다. 해당 레지스터나 휘발성 설정이 없으면 KW_ENOTSUP, 잠겨 있으면 KW_EPROT다. 다시
 *           읽은 값이 다르거나 한 번만 설정할 수 있는 비트가 드라이버가 기억하는 값과 다르면 KW_EIO다.
 */
KW_THIN int kw_flash_sreg(const struct kw_device *dev, uint32_t reg, uint32_t mask_val, uint8_t *now);
/**
 * \~english @brief Sets a lock that a program cannot take back: the only way to one.
 *           what: KW_FLASH_SEAL_*, key: KW_FLASH_SEAL_KEY(what).
 *             KW_OK        done and read back, or it was so already (then nothing was written)
 *             KW_EINVAL    wrong key or unknown `what`; nothing was sent
 *             KW_EPERM     the lock would freeze the protection of a boot slot (KW_FLASH_SEAL_KEY_SLOTS(what) says that this is
 *                          meant), or it is a permanent one and the board does not allow it (kw,permanent-locks), the chip is not
 *                          known exactly (KW_FLASH_CAP_AMBIGUOUS, KW_FLASH_CAP_SIZE_DOUBT) or the device is read-only, or the
 *                          status registers would be locked with another range in force than that of kw,protect-at-start, which
 *                          the next start could not set any more
 *             KW_ENOTSUP   the chip has no such lock
 *             KW_EPROT     the status registers are locked by something else
 *           KW_EIO       the bit did not set, or could not be read back: calling again is harmless KW_FLASH_SEAL_SR_PERM:
 *                        GigaDevice and Puya sell it "on special order"; whether another part obeys the bits is not stated.
 * \~korean  @brief 프로그램으로 되돌릴 수 없는 잠금을 설정하는 유일한 방법이다.
 *           what은 KW_FLASH_SEAL_*, key는 KW_FLASH_SEAL_KEY(what)다. KW_OK이면 설정 후 다시 읽어 확인했거나 이미 그 상태였다(이
 *           경우 쓰지 않음). 키가 틀리거나 `what`을 알 수 없으면 아무것도 보내지 않고 KW_EINVAL을 반환한다. 다음 경우는
 *           KW_EPERM이다. 부트 slot의 보호가 고정되거나(KW_FLASH_SEAL_KEY_SLOTS(what)으로 의도를 확인할 수 있다), 영구 잠금인데
 *           보드가 허용하지 않거나(kw,permanent-locks), 칩을 정확히 알 수 없거나(KW_FLASH_CAP_AMBIGUOUS,
 *           KW_FLASH_CAP_SIZE_DOUBT), 장치가 읽기 전용이거나, kw,protect-at-start와 다른 범위가 적용된 채 상태 레지스터가 잠겨
 *           다음 시작 때 그 범위를 설정하지 못하게 되는 경우다. 칩에 해당 잠금이 없으면 KW_ENOTSUP, 상태 레지스터가 다른 이유로
 *           잠겨 있으면 KW_EPROT다. 비트가 설정되지 않았거나 다시 읽지 못하면 KW_EIO이며 다시 호출해도 안전하다. GigaDevice와
 *           Puya는 KW_FLASH_SEAL_SR_PERM을 특별 주문으로 판매한다. 다른 부품이 해당 비트를 따르는지는 명시되지 않았다.
 */
KW_THIN int kw_flash_seal(const struct kw_device *dev, uint32_t what, uint32_t key);

/* ---- security registers and unique ID -------------------------------------------------------------
 * 보안 레지스터와 고유 ID */
/**
 * \~english @brief The security registers are one area of sec_count * sec_size bytes: register n is [n * sec_size, (n + 1) *
 *           sec_size).
 *           Reads any part of the area. KW_OK; KW_EINVAL: beyond the area, len 0, buf NULL.
 * \~korean  @brief 보안 레지스터 전체는 sec_count * sec_size바이트의 연속 영역이다.
 *           레지스터 n의 범위는 [n * sec_size, (n + 1) * sec_size)다. 영역의 어느 부분이든 읽을 수 있다. 성공은 KW_OK다. 영역을
 *           벗어나거나 len이 0이거나 buf가 NULL이면 KW_EINVAL이다.
 */
KW_THIN int kw_flash_sec_read(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len);
/**
 * \~english @brief The security registers are closed for writing.
 *           This opens register `reg` for the next call: that one may be a kw_flash_sec_write() or a kw_flash_sec_erase() of this
 *           register. Any call of this device by any thread uses the permission up, whatever comes of it, but for kw_flash_info()
 *           and kw_flash_geometry(): nothing stays open by mistake.
 *
 *               r = kw_flash_sec_unlock(dev, 1, KW_FLASH_SEC_KEY(1));
 *               if (r == KW_OK)
 *                   r = kw_flash_sec_write(dev, fi.sec_size, buf, len);
 *
 *           KW_OK; KW_EINVAL: wrong key; KW_ENOTSUP: no such register; KW_EPERM: read-only device.
 * \~korean  @brief 보안 레지스터는 쓰기가 막혀 있다.
 *           다음 호출 한 번에 한해 레지스터 `reg`를 열어 이 레지스터의 kw_flash_sec_write() 또는 kw_flash_sec_erase()를 허용한다.
 *           kw_flash_info()와 kw_flash_geometry()를 제외하고는 어느 스레드든 이 장치를 호출하면 결과와 관계없이 권한을 소진하므로
 *           실수로 열린 채 남지 않는다. r = kw_flash_sec_unlock(dev, 1, KW_FLASH_SEC_KEY(1)); if (r == KW_OK) r =
 *           kw_flash_sec_write(dev, fi.sec_size, buf, len); 성공은 KW_OK, 키가 틀리면 KW_EINVAL, 해당 레지스터가 없으면
 *           KW_ENOTSUP, 읽기 전용 장치면 KW_EPERM이다.
 */
KW_THIN int kw_flash_sec_unlock(const struct kw_device *dev, uint32_t reg, uint32_t key);
/**
 * \~english @brief Programs a part of one register; each bit ends as old AND new.
 *           KW_OK; KW_EINVAL as above; KW_EPERM: the call before this one was not the kw_flash_sec_unlock() of this register
 *           (another thread that uses the chip can come between them: repeat both), the range is in more than one register, or
 *           read-only device; KW_EPROT: the register is locked for ever; KW_EIO. Behind the first three nothing was sent.
 * \~korean  @brief 레지스터 하나의 일부분에 기록한다.
 *           각 비트의 최종값은 기존 값과 새 값의 AND다. 성공은 KW_OK, KW_EINVAL은 위와 같다. 직전 호출이 이 레지스터의
 *           kw_flash_sec_unlock()이 아니었거나(칩을 쓰는 다른 스레드가 끼어들 수 있으므로 두 호출을 모두 반복한다), 범위가 여러
 *           레지스터에 걸치거나, 장치가 읽기 전용이면 KW_EPERM이다. 레지스터가 영구 잠김 상태면 KW_EPROT다. KW_EIO도 가능하다.
 *           처음 세 가지 오류에서는 아무것도 보내지 않았다.
 */
KW_THIN int kw_flash_sec_write(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len);
/**
 * \~english @brief Erases one register: off is a multiple of sec_size, len is sec_size.
 *           Results as kw_flash_sec_write().
 * \~korean  @brief 레지스터 하나를 지운다.
 *           off는 sec_size의 배수이고 len은 sec_size다. 결과는 kw_flash_sec_write()와 같다.
 */
KW_THIN int kw_flash_sec_erase(const struct kw_device *dev, uint32_t off, uint32_t len);
/**
 * \~english @brief Reads the unique ID of the chip: uid_len bytes into buf, which has room for `len`.
 *           KW_OK; KW_EINVAL: len < uid_len, buf NULL; KW_ENOTSUP: the chip has none (Macronix).
 * \~korean  @brief 칩의 고유 ID를 읽는다.
 *           `len`바이트 공간이 있는 buf에 uid_len바이트를 넣는다. 성공은 KW_OK, len < uid_len이거나 buf가 NULL이면 KW_EINVAL,
 *           칩에 고유 ID가 없으면(Macronix) KW_ENOTSUP이다.
 */
KW_THIN int kw_flash_uid(const struct kw_device *dev, uint8_t *buf, uint32_t len);
/**
 * \~english @brief Sends one command of this chip that the class does not know, between two complete operations of others.
 *           KW_OK; KW_EINVAL: c NULL, data NULL with len != 0, address or address + len beyond the end of the chip, a program or
 *           erase command with another number of address bytes than the chip takes or with its address on other lines, or an
 *           address on two or four lines in a command that the driver does not know and that may change something; KW_EPERM: the
 *           board does not list the opcode in kw,user-opcodes, it is one that the driver never passes on (it would change a mode,
 *           a lock, the protection or a security register, erase the whole chip, or be a write enable), a program or erase
 *           command or KW_FLASH_CMD_WREN on a read-only device, or a command that may change the array and whose 64 KiB block
 *           holds a part of an area that is closed for writing (kw/guard.h); KW_EGUARD: a command that may change something,
 *           behind a trip. "May change something": a program or erase command, KW_FLASH_CMD_WREN, data to the chip, or no data.
 *           An opcode that the driver does not know is judged by `addr` alone: list none that takes its address in another form.
 * \~korean  @brief 다른 작업과 겹치지 않게 그 사이에 이 클래스가 모르는 칩 명령 하나를 보낸다.
 *           성공은 KW_OK다. c가 NULL이거나, len != 0인데 data가 NULL이거나, 주소 또는 주소 + len이 칩 끝을 넘거나, 기록이나
 *           지우기 명령의 주소 바이트 수나 주소 전송선이 칩과 맞지 않거나, 드라이버가 모르고 변경 가능성이 있는 명령의 주소가
 *           2선이나 4선을 쓰면 KW_EINVAL이다. 보드의 kw,user-opcodes에 opcode가 없거나, 드라이버가 전달하지 않는 명령(모드, 잠금,
 *           보호 설정, 보안 레지스터 변경, 칩 전체 지우기 또는 쓰기 허용)이거나, 읽기 전용 장치에 기록이나 지우기 명령 또는
 *           KW_FLASH_CMD_WREN을 보내거나, 배열을 바꿀 가능성이 있는 명령의 64 KiB 블록이 쓰기 금지 영역과 일부라도
 *           겹치면(kw/guard.h) KW_EPERM이다. 보호 장치가 발동한 뒤 변경 가능성이 있는 명령을 보내면 KW_EGUARD다. 변경 가능성이
 *           있는 경우는 기록이나 지우기 명령, KW_FLASH_CMD_WREN, 칩으로 데이터를 보내거나 데이터가 없는 경우다. 드라이버가 모르는
 *           opcode는 `addr`만으로 판단하므로 주소를 다른 형식으로 받는 명령은 목록에 넣지 않는다.
 */
KW_THIN int kw_flash_cmd(const struct kw_device *dev, const struct kw_flash_cmd *c);

#ifndef KW_MODULE_BUILD
/**
 * \~english @brief Built-in code: one jump through the table of the device.
 * \~korean  @brief 내장 코드에서는 장치의 표를 거쳐 한 번 분기한다.
 */
KW_THIN int kw_flash_read(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    return KW_API(dev, struct kw_flash_ops)->read(dev, off, buf, len);
}
KW_THIN int kw_flash_geometry(const struct kw_device *dev, struct kw_storage_geometry *g)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    return KW_API(dev, struct kw_flash_ops)->geometry(dev, g);
}
KW_THIN int kw_flash_info(const struct kw_device *dev, struct kw_flash_info *fi)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    return KW_API(dev, struct kw_flash_ops)->info(dev, fi);
}
KW_THIN int kw_flash_write(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->write != NULL ? ops->write(dev, off, buf, len) : KW_ENOTSUP;
}
KW_THIN int kw_flash_erase(const struct kw_device *dev, uint32_t off, uint32_t len)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->erase != NULL ? ops->erase(dev, off, len) : KW_ENOTSUP;
}
KW_THIN int kw_flash_protect(const struct kw_device *dev, struct kw_flash_range *r, uint32_t how)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->protect != NULL ? ops->protect(dev, r, how) : KW_ENOTSUP;
}
KW_THIN int kw_flash_protection(const struct kw_device *dev, struct kw_flash_prot *p)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->protection != NULL ? ops->protection(dev, p) : KW_ENOTSUP;
}
KW_THIN int kw_flash_sreg(const struct kw_device *dev, uint32_t reg, uint32_t mask_val, uint8_t *now)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->sreg != NULL ? ops->sreg(dev, reg, mask_val, now) : KW_ENOTSUP;
}
KW_THIN int kw_flash_seal(const struct kw_device *dev, uint32_t what, uint32_t key)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->seal != NULL ? ops->seal(dev, what, key) : KW_ENOTSUP;
}
KW_THIN int kw_flash_sec_read(const struct kw_device *dev, uint32_t off, void *buf, uint32_t len)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->sec_read != NULL ? ops->sec_read(dev, off, buf, len) : KW_ENOTSUP;
}
KW_THIN int kw_flash_sec_write(const struct kw_device *dev, uint32_t off, const void *buf, uint32_t len)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->sec_write != NULL ? ops->sec_write(dev, off, buf, len) : KW_ENOTSUP;
}
KW_THIN int kw_flash_sec_erase(const struct kw_device *dev, uint32_t off, uint32_t len)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->sec_erase != NULL ? ops->sec_erase(dev, off, len) : KW_ENOTSUP;
}
KW_THIN int kw_flash_sec_unlock(const struct kw_device *dev, uint32_t reg, uint32_t key)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->sec_unlock != NULL ? ops->sec_unlock(dev, reg, key) : KW_ENOTSUP;
}
KW_THIN int kw_flash_uid(const struct kw_device *dev, uint8_t *buf, uint32_t len)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->uid != NULL ? ops->uid(dev, buf, len) : KW_ENOTSUP;
}
KW_THIN int kw_flash_cmd(const struct kw_device *dev, const struct kw_flash_cmd *c)
{
    KW_DEVICE_REQUIRE(FLASH, dev);
    const struct kw_flash_ops *ops = KW_API(dev, struct kw_flash_ops);

    return ops->cmd != NULL ? ops->cmd(dev, c) : KW_ENOTSUP;
}
#endif

#if KW_CFG_DRIVER_MODULES
/**
 * \~english @brief What a loadable flash driver calls instead of kw_driver_register(): same arguments, results and context.
 * \~korean  @brief 적재형 플래시 드라이버가 kw_driver_register() 대신 호출한다.
 *           인자, 결과, 호출 문맥은 같다.
 */
int kw_flash_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

#endif /* KW_DRIVERS_FLASH_H / KW_DRIVERS_FLASH_H 헤더 가드 */
