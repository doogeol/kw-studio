/**
 * @file
 * \~english @brief Class "spmi" (KW_CLASS_SPMI): SPMI buses, the two-wire bus between a processor and its power management chips.
 *           The system is the controller; a slave has 65536 registers of 8 bits and a number from 0 to 15 on the bus.
 *
 *           kw_spmi_read(), kw_spmi_write() and kw_spmi_update() choose the commands by themselves and are what a consumer needs.
 *           The calls below them send exactly one command of a given kind, for a slave that understands only some of them. Every
 *           call takes the lock of the bus once and tests under it that the controller is ready. None repeats a command.
 *
 *           Contexts: "thread" is a thread with interrupts enabled that holds no spinlock, "boot" the time before the calling
 *           core schedules, "any" also an interrupt handler.
 * \~korean  @brief 프로세서와 전원 관리 칩을 잇는 2선 SPMI 버스 클래스 "spmi"(KW_CLASS_SPMI).
 *           시스템은 컨트롤러다. 슬레이브에는 8비트 레지스터 65536개가 있으며 버스 번호는 0~15다. 사용자는 알아서 명령을 고르는
 *           kw_spmi_read(), kw_spmi_write(), kw_spmi_update()를 쓰면 된다. 그 아래 함수들은 일부 명령만 이해하는 슬레이브를 위해
 *           지정한 종류의 명령을 정확히 하나 보낸다. 모든 호출은 버스 락을 한 번 잡고 그 안에서 컨트롤러가 준비됐는지 확인한다.
 *           명령을 재시도하지 않는다. "스레드"는 인터럽트를 켜고 스핀락을 잡지 않은 스레드다. "부팅"은 호출 코어가 스케줄링을
 *           시작하기 전이다. "어느 문맥에서나"에는 인터럽트 핸들러도 포함한다.
 */
#ifndef KW_DRIVERS_SPMI_H
#define KW_DRIVERS_SPMI_H

#include <stdint.h>
#include <kw/device.h>
#include <kw/drv_os.h>

/**
 * \~english @brief Base opcodes: the command byte of a sequence without the bits that carry a length, an address or data.
 * \~korean  @brief 기본 opcode.
 *           시퀀스의 명령 바이트에서 길이, 주소나 데이터를 담은 비트를 뺀 값이다.
 */
#define KW_SPMI_CMD_EXT_WRITE   0x00u   /**<
     * \~english @brief 8-bit address, 1 to 16 bytes
     * \~korean  @brief 8비트 주소, 1~16바이트
     */
#define KW_SPMI_CMD_RESET       0x10u
#define KW_SPMI_CMD_SLEEP       0x11u
#define KW_SPMI_CMD_SHUTDOWN    0x12u
#define KW_SPMI_CMD_WAKEUP      0x13u
#define KW_SPMI_CMD_EXT_READ    0x20u   /**<
     * \~english @brief 8-bit address, 1 to 16 bytes
     * \~korean  @brief 8비트 주소, 1~16바이트
     */
#define KW_SPMI_CMD_EXT_WRITEL  0x30u   /**<
     * \~english @brief 16-bit address, 1 to 8 bytes
     * \~korean  @brief 16비트 주소, 1~8바이트
     */
#define KW_SPMI_CMD_EXT_READL   0x38u   /**<
     * \~english @brief 16-bit address, 1 to 8 bytes
     * \~korean  @brief 16비트 주소, 1~8바이트
     */
#define KW_SPMI_CMD_WRITE       0x40u   /**<
     * \~english @brief 5-bit address, 1 byte
     * \~korean  @brief 5비트 주소, 1바이트
     */
#define KW_SPMI_CMD_READ        0x60u   /**<
     * \~english @brief 5-bit address, 1 byte
     * \~korean  @brief 5비트 주소, 1바이트
     */
#define KW_SPMI_CMD_ZERO_WRITE  0x80u   /**<
     * \~english @brief register 0, 7 data bits
     * \~korean  @brief 레지스터 0, 데이터 7비트
     */

/**
 * \~english @brief The slave id that every call takes: bits 3:0 the number on the bus, plus
 * \~korean  @brief 모든 호출이 받는 슬레이브 ID.
 *           비트 3:0의 버스 번호에 다음 플래그를 더한다.
 */
#define KW_SPMI_SID_GROUP 0x80u     /**<
     * \~english @brief the number is that of a group: writes and commands only.
     *           The answer of the bus has the opposite sense then: a member that saw an error reports it
     * \~korean  @brief 그룹 번호다.
     *           쓰기와 명령만 가능하다. 버스 응답의 의미가 반대로 바뀌어 오류를 감지한 구성원이 이를 보고한다.
     */
#define KW_SPMI_SID_NOACK 0x40u     /**<
     * \~english @brief a slave of version 1.0: it never acknowledges, so its answer is not looked at
     * \~korean  @brief 버전 1.0 슬레이브.
     *           ACK를 보내지 않으므로 응답을 확인하지 않는다.
     */

/**
 * \~english @brief Returns the command byte on the wire for the base opcode op.
 *           addr: register address, used by the 5-bit forms; len: number of data bytes, 1 to 16 (long forms: 1 to 8); d0: the 7
 *           data bits of a write to register 0, ignored by every other opcode. For controllers that send raw frames. Any context.
 * \~korean  @brief 기본 opcode op에 해당하는 실제 버스 명령 바이트를 반환한다.
 *           addr는 5비트 형식에 쓸 레지스터 주소다. len은 데이터 바이트 수로 1~16이며 긴 형식이면 1~8이다. d0는 레지스터 0에 쓸
 *           데이터 7비트이며 다른 opcode는 무시한다. 원시 프레임을 보내는 컨트롤러용이다. 어느 문맥에서나 호출한다.
 */
static inline uint8_t kw_spmi_wire_cmd(uint8_t op, uint16_t addr, uint32_t len, uint8_t d0)
{
    if (op & 0x80u)
        return (uint8_t)(0x80u | (d0 & 0x7Fu));
    if (op & 0x40u)
        return (uint8_t)(op | (addr & 0x1Fu));
    if (op & 0x20u)
        return (uint8_t)(op | ((len - 1u) & ((op & 0x10u) ? 7u : 15u)));
    if (op & 0x10u)
        return op;
    return (uint8_t)(op | ((len - 1u) & 15u));
}

/**
 * \~english @brief Operations of a controller driver, all mandatory: "mandatory-ops": 3 in classes.json.
 *           The class calls them with the bus lock held, the controller ready and every range checked. opcode is a base opcode.
 *           KW_OK; KW_EIO: parity error, no answer, command refused (with KW_SPMI_SID_GROUP: a member has reported an error);
 *           KW_ETIMEOUT: the controller never finished; KW_ENOTSUP: an opcode that the IP cannot send. Thread or boot.
 * \~korean  @brief 컨트롤러 드라이버의 연산은 모두 필수다(classes.json의 "mandatory-ops"는 3).
 *           클래스가 버스 락을 잡고 컨트롤러 준비 상태와 모든 범위를 확인한 뒤 호출한다. opcode는 기본 opcode다. 성공은 KW_OK,
 *           패리티 오류, 무응답 또는 명령 거부(KW_SPMI_SID_GROUP이면 구성원이 오류 보고)는 KW_EIO다. 컨트롤러가 끝내지 못하면
 *           KW_ETIMEOUT, IP가 보낼 수 없는 opcode면 KW_ENOTSUP이다. 스레드나 부팅 중에 호출한다.
 */
struct kw_spmi_ops {
    /**
     * \~english @brief KW_SPMI_CMD_RESET, _SLEEP, _SHUTDOWN, _WAKEUP.
     * \~korean  @brief KW_SPMI_CMD_RESET, _SLEEP, _SHUTDOWN, _WAKEUP 명령
     */
    int (*cmd)(const struct kw_device *dev, uint8_t opcode, uint8_t sid);
    /**
     * \~english @brief KW_SPMI_CMD_READ, _EXT_READ, _EXT_READL: len bytes from addr into buf.
     *           A frame with a parity error or without an answer is KW_EIO, never data.
     * \~korean  @brief KW_SPMI_CMD_READ, _EXT_READ, _EXT_READL로 addr부터 len바이트를 읽어 buf에 넣는다.
     *           패리티 오류나 무응답이면 데이터 대신 KW_EIO로 처리한다.
     */
    int (*read_cmd)(const struct kw_device *dev, uint8_t opcode, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len);
    /**
     * \~english @brief KW_SPMI_CMD_WRITE, _EXT_WRITE, _EXT_WRITEL; _ZERO_WRITE with addr 0, len 1 and the 7-bit value in buf[0].
     * \~korean  @brief KW_SPMI_CMD_WRITE, _EXT_WRITE, _EXT_WRITEL을 쓴다.
     *           _ZERO_WRITE에는 addr 0, len 1과 buf[0]의 7비트 값을 준다.
     */
    int (*write_cmd)(const struct kw_device *dev, uint8_t opcode, uint8_t sid, uint16_t addr, const uint8_t *buf,
                     uint32_t len);
};

/**
 * \~english @brief Class part of a bus: the FIRST member of struct <driver>_data of every SPMI controller driver.
 *           32 bytes.
 * \~korean  @brief 버스에서 클래스가 관리하는 부분.
 *           모든 SPMI 컨트롤러 드라이버의 struct <driver>_data 첫 멤버다. 32바이트다.
 */
struct kw_spmi_bus {
    kw_drv_mutex_t lock;            /**<
         * \~english @brief one call at a time, with all commands that it takes (recursive)
         * \~korean  @brief 필요한 명령을 모두 포함해 한 번에 한 호출만 처리한다(재귀 잠금).
         */
};

/* ---- what a controller driver calls -------------------------------------------------------------------
 * 컨트롤러 드라이버가 호출하는 함수 */
/**
 * \~english @brief Prepares the class part.
 *           For probe(), once. Boot or thread.
 * \~korean  @brief 클래스 부분을 준비한다.
 *           probe()에서 한 번만 호출한다. 부팅 중이나 스레드에서 쓴다.
 */
void kw_spmi_bus_init(const struct kw_device *dev);
/**
 * \~english @brief For suspend() and remove(): waits for the call that is running and keeps others out until
 *           kw_spmi_bus_unlock().
 *           KW_OK; KW_EISR: not locked. The result must be used. Thread.
 * \~korean  @brief suspend()와 remove()에서 현재 호출이 끝나기를 기다리고 kw_spmi_bus_unlock()까지 다른 호출을 막는다.
 *           성공은 KW_OK, KW_EISR면 락을 잡지 못했다. 반환값을 반드시 확인한다. 스레드에서 호출한다.
 */
__attribute__((warn_unused_result)) int kw_spmi_bus_lock(const struct kw_device *dev);
/**
 * \~english @brief Releases what kw_spmi_bus_lock() took.
 *           Thread.
 * \~korean  @brief kw_spmi_bus_lock()으로 잡은 락을 푼다.
 *           스레드에서 호출한다.
 */
void kw_spmi_bus_unlock(const struct kw_device *dev);
#if KW_CFG_DRIVER_MODULES
/**
 * \~english @brief What a loadable SPMI controller driver calls instead of kw_driver_register(): same arguments, results,
 *           context.
 * \~korean  @brief 적재형 SPMI 컨트롤러 드라이버가 kw_driver_register() 대신 호출한다.
 *           인자, 결과, 호출 문맥은 같다.
 */
int kw_spmi_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

/* ---- controller calls of the class core ------------------------------------------------------------------
 * 클래스 코어가 컨트롤러에 하는 호출 */
/**
 * \~english @brief The operations above through the table of the device, for spmi_core.c: the bus lock is held.
 * \~korean  @brief spmi_core.c에서 버스 락을 잡고 장치의 표를 통해 위 연산을 호출한다.
 */
#ifndef KW_MODULE_BUILD
/**
 * \~english @brief cmd() of the driver.
 *           Thread or boot.
 * \~korean  @brief 드라이버의 cmd().
 *           스레드나 부팅 중에 호출한다.
 */
static inline __attribute__((always_inline)) int kw_spmi_ctlr_cmd(const struct kw_device *dev, uint8_t opcode, uint8_t sid)
{
    return KW_API(dev, struct kw_spmi_ops)->cmd(dev, opcode, sid);
}
/**
 * \~english @brief read_cmd() of the driver.
 *           Thread or boot.
 * \~korean  @brief 드라이버의 read_cmd().
 *           스레드나 부팅 중에 호출한다.
 */
static inline __attribute__((always_inline)) int kw_spmi_ctlr_read_cmd(const struct kw_device *dev, uint8_t opcode,
                                                                       uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len)
{
    return KW_API(dev, struct kw_spmi_ops)->read_cmd(dev, opcode, sid, addr, buf, len);
}
/**
 * \~english @brief write_cmd() of the driver.
 *           Thread or boot.
 * \~korean  @brief 드라이버의 write_cmd().
 *           스레드나 부팅 중에 호출한다.
 */
static inline __attribute__((always_inline)) int kw_spmi_ctlr_write_cmd(const struct kw_device *dev, uint8_t opcode,
                                                                        uint8_t sid, uint16_t addr, const uint8_t *buf,
                                                                        uint32_t len)
{
    return KW_API(dev, struct kw_spmi_ops)->write_cmd(dev, opcode, sid, addr, buf, len);
}
#endif

/* ---- the bus --------------------------------------------------------------------------------------------------
 * 버스 */
/**
 * \~english @brief Results of all calls: KW_OK; KW_EINVAL, before the bus is touched: a number above 15 or an unknown flag in
 *           sid, a read with KW_SPMI_SID_GROUP, buf NULL, len 0, a range that leaves the address space, or what the call
 *           names; KW_EIO: parity error, no slave has answered, or it has refused; KW_ETIMEOUT: the controller did not
 *           finish; KW_ENOTSUP: it cannot send the command; KW_ENODEV: it is not ready; KW_EISR: the caller may not block.
 *           Thread or boot.
 * \~korean  @brief 모든 호출에 공통된 결과다.
 *           성공은 KW_OK다. sid의 번호가 15를 넘거나 알 수 없는 플래그가 있는 경우, KW_SPMI_SID_GROUP으로 읽기, buf가 NULL, len이
 *           0, 주소 공간을 벗어난 범위 또는 각 호출에 명시한 경우에는 버스를 건드리기 전에 KW_EINVAL을 반환한다. 패리티 오류,
 *           슬레이브 무응답이나 거부는 KW_EIO다. 컨트롤러가 끝내지 못하면 KW_ETIMEOUT, 명령을 보낼 수 없으면 KW_ENOTSUP, 준비되지
 *           않았으면 KW_ENODEV, 호출자가 블록할 수 없으면 KW_EISR다. 스레드나 부팅 중에 호출한다.
 */

/**
 * \~english @brief Reads len registers (1 to 65536) from addr on into buf.
 *           The range is split into commands: up to 0xFF extended ones (at most 16 bytes, never across 0x100), above it extended
 *           long ones (at most 8 bytes). It ends at the first that fails.
 * \~korean  @brief addr부터 레지스터 len개(1~65536)를 읽어 buf에 담는다.
 *           범위를 나눠 0xFF까지는 확장 명령(최대 16바이트, 0x100 경계를 넘지 않음), 그 위는 긴 확장 명령(최대 8바이트)을 쓴다.
 *           처음 실패한 명령에서 끝낸다.
 */
int kw_spmi_read(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len);
/**
 * \~english @brief Writes len registers (1 to 65536) from addr on, split like a read.
 *           If one command fails, those before it have arrived. A write to a group that nobody belongs to returns KW_OK: the bus
 *           cannot tell "all have taken it" from "nobody is there".
 * \~korean  @brief addr부터 레지스터 len개(1~65536)에 쓴다.
 *           읽기와 같은 방식으로 나눈다. 명령이 하나 실패해도 이전 명령은 도착했다. 빈 그룹에 쓰면 KW_OK다. 버스는 모두 받았는지
 *           아무도 없는지 구분하지 못한다.
 */
int kw_spmi_write(const struct kw_device *bus, uint8_t sid, uint16_t addr, const uint8_t *buf, uint32_t len);
/**
 * \~english @brief Register addr = (register & ~mask) | (value & mask), read and written under one hold of the lock.
 *           Nothing is written if nothing would change. KW_EINVAL also for a group.
 * \~korean  @brief 락을 한 번 잡고 addr 레지스터를 읽어 (register & ~mask) | (value & mask)를 쓴다.
 *           바뀌는 값이 없으면 쓰지 않는다. 그룹에도 KW_EINVAL을 반환한다.
 */
int kw_spmi_update(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t mask, uint8_t value);
/**
 * \~english @brief Sends KW_SPMI_CMD_RESET, _SLEEP, _SHUTDOWN or _WAKEUP.
 *           KW_EINVAL for every other opcode.
 * \~korean  @brief KW_SPMI_CMD_RESET, _SLEEP, _SHUTDOWN 또는 _WAKEUP을 보낸다.
 *           다른 opcode면 KW_EINVAL이다.
 */
int kw_spmi_command(const struct kw_device *bus, uint8_t sid, uint8_t opcode);

/**
 * \~english @brief One command of the kind that the name says.
 * \~korean  @brief 이름에 적힌 종류의 명령 한 건
 */
/**
 * \~english @brief Register read, addr 0 to 0x1F.
 * \~korean  @brief 레지스터 읽기.
 *           addr는 0~0x1F
 */
int kw_spmi_reg_read(const struct kw_device *bus, uint8_t sid, uint8_t addr, uint8_t *value);
/**
 * \~english @brief Register write, addr 0 to 0x1F.
 * \~korean  @brief 레지스터 쓰기.
 *           addr는 0~0x1F
 */
int kw_spmi_reg_write(const struct kw_device *bus, uint8_t sid, uint8_t addr, uint8_t value);
/**
 * \~english @brief Write of register 0, value 0 to 0x7F: the shortest command there is.
 * \~korean  @brief 레지스터 0에 값 0~0x7F를 쓴다.
 *           가장 짧은 명령이다.
 */
int kw_spmi_reg0_write(const struct kw_device *bus, uint8_t sid, uint8_t value);
/**
 * \~english @brief Extended read, len 1 to 16, addr + len at most 0x100.
 * \~korean  @brief 확장 읽기.
 *           len은 1~16, addr + len은 최대 0x100
 */
int kw_spmi_ext_read(const struct kw_device *bus, uint8_t sid, uint8_t addr, uint8_t *buf, uint32_t len);
/**
 * \~english @brief Extended write, len 1 to 16, addr + len at most 0x100.
 * \~korean  @brief 확장 쓰기.
 *           len은 1~16, addr + len은 최대 0x100
 */
int kw_spmi_ext_write(const struct kw_device *bus, uint8_t sid, uint8_t addr, const uint8_t *buf, uint32_t len);
/**
 * \~english @brief Extended long read, len 1 to 8, addr + len at most 0x10000.
 * \~korean  @brief 긴 확장 읽기.
 *           len은 1~8, addr + len은 최대 0x10000
 */
int kw_spmi_extl_read(const struct kw_device *bus, uint8_t sid, uint16_t addr, uint8_t *buf, uint32_t len);
/**
 * \~english @brief Extended long write, len 1 to 8, addr + len at most 0x10000.
 * \~korean  @brief 긴 확장 쓰기.
 *           len은 1~8, addr + len은 최대 0x10000
 */
int kw_spmi_extl_write(const struct kw_device *bus, uint8_t sid, uint16_t addr, const uint8_t *buf, uint32_t len);

#endif /* KW_DRIVERS_SPMI_H / KW_DRIVERS_SPMI_H 헤더 가드 */
