/**
 * @file
 * \~english @brief kw-rtos: the shared block, the first bytes of data RAM, as this firmware sees it.
 *
 *           Whatever ran before the firmware (the ROM of the chip, perhaps a loader) and the firmware itself pass data through
 *           it: which slot was started and why, a request for the next start, and the gates through which the firmware takes over
 *           the cores that wait in the ROM. The layout, the constants and the protocol of the gates and of the relay word are
 *           fixed by the boot contract, a document with a version; this header is the firmware's own copy of that data format and
 *           shares no code with the other stages. Reference: boot-contract.md in the documents of the repository, section 5.
 *
 *             offset 0   relay word          address of the vector table of the running image, for a CPU without VTOR
 *             offset 4   struct kw_boot_info what was started and how; written before the firmware runs
 *             offset 36  struct kw_boot_req  request of the firmware for the next start
 *             offset 48  struct kw_boot_gate one for every core but core 0; core c uses gate[c - 1]
 *
 *           arch/common/image.ld.in reserves KW_BOOT_SHARE_SIZE bytes at the base of data RAM. Nothing else may be placed there,
 *           and start code neither initialises nor clears it: after power-on the block holds random bits until somebody has
 *           written them. Usable from assembly: the numbers have no suffix.
 * \~korean  @brief kw-rtos 펌웨어가 보는 공유 블록으로 데이터 RAM의 맨 앞에 있다.
 *           펌웨어와 그보다 먼저 실행된 단계(칩 ROM, 경우에 따라 로더)가 이 블록으로 부팅한 slot과 이유, 다음 부팅 요청, ROM에서
 *           대기하는 코어를 펌웨어가 인계받을 게이트를 주고받는다. 배치, 상수, 게이트와 중계 워드의 프로토콜은 버전이 있는 부트
 *           규약에 정해져 있다. 이 헤더는 펌웨어 자체의 데이터 형식 사본이며 다른 단계와 코드를 공유하지 않는다. 저장소 문서
 *           boot-contract.md 5절을 참고한다. 오프셋 0의 중계 워드는 VTOR가 없는 CPU를 위한 실행 이미지의 벡터 테이블 주소다.
 *           오프셋 4의 struct kw_boot_info에는 무엇을 어떻게 부팅했는지 펌웨어 실행 전에 쓴다. 오프셋 36의 struct kw_boot_req는
 *           펌웨어의 다음 부팅 요청이다. 오프셋 48의 struct kw_boot_gate는 코어 0을 뺀 각 코어에 하나씩 있다. 코어 c는 gate[c -
 *           1]을 쓴다. arch/common/image.ld.in이 데이터 RAM 시작 부분에 KW_BOOT_SHARE_SIZE바이트를 확보한다. 여기에 다른 것을
 *           두면 안 된다. 시작 코드가 초기화하거나 지우지 않으므로 전원을 켠 뒤 누군가 쓸 때까지 임의의 비트가 들어 있다. 숫자에
 *           접미사가 없어 어셈블리에서도 쓸 수 있다.
 */
#ifndef KW_BOOT_SHARE_H
#define KW_BOOT_SHARE_H

/**
 * \~english @brief Version of the block, of its constants and of the two protocols (kw_boot_info.version).
 *           A block with another number must not be read any further.
 * \~korean  @brief 블록과 그 상수, 두 프로토콜의 버전이다(kw_boot_info.version).
 *           버전 번호가 다르면 블록을 더 읽으면 안 된다.
 */
#define KW_BOOT_SHARE_VERSION 1
/**
 * \~english @brief Address of the block.
 *           A host test points it at an array of its own.
 * \~korean  @brief 블록 주소다.
 *           호스트 테스트에서는 자체 배열을 가리킨다.
 */
#ifndef KW_BOOT_SHARE_BASE
#define KW_BOOT_SHARE_BASE   KW_DT_DATA_RAM_BASE
#endif
/**
 * \~english @brief Cores that the block has room for: gates + 1.
 * \~korean  @brief 블록이 수용할 코어 수는 게이트 수 + 1이다.
 */
#ifndef KW_BOOT_NUM_CPUS
#ifdef KW_DT_NUM_CPUS
#define KW_BOOT_NUM_CPUS     KW_DT_NUM_CPUS
#else
#define KW_BOOT_NUM_CPUS     1          /**<
     * \~english @brief a set without a devicetree
     * \~korean  @brief devicetree가 없는 빌드 세트
     */
#endif
#endif

#define KW_BOOT_GATE_OFFSET  48         /**<
     * \~english @brief of gate[0]
     * \~korean  @brief gate[0]의 오프셋
     */
#define KW_BOOT_GATE_SIZE    12         /**<
     * \~english @brief of one gate
     * \~korean  @brief 게이트 하나의 크기
     */
#define KW_BOOT_STOP         0x53544F50 /**<
     * \~english @brief gate.cmd: core 0 is here in THIS boot, answer
     * \~korean  @brief gate.cmd에 코어 0이 이번 부팅에 도달했음을 알리고 응답을 요청한다.
     */
#define KW_BOOT_SEEN         0x5345454E /**<
     * \~english @brief gate.ack: the core of the gate is alive and waits
     * \~korean  @brief gate.ack로 이 게이트의 코어가 살아 있고 대기 중임을 알린다.
     */
#define KW_BOOT_GO           0x474F4F4F /**<
     * \~english @brief gate.cmd: jump to gate.entry
     * \~korean  @brief gate.cmd로 gate.entry에 점프하도록 한다.
     */

/**
 * \~english @brief Bytes of the block: a multiple of 8, because the handler stacks follow it.
 * \~korean  @brief 블록 크기는 바이트 단위이며 뒤에 핸들러 스택이 오므로 8의 배수다.
 */
#define KW_BOOT_SHARE_SIZE   ((KW_BOOT_GATE_OFFSET + KW_BOOT_GATE_SIZE * (KW_BOOT_NUM_CPUS - 1) + 7) / 8 * 8)

/**
 * \~english @brief The last bytes of data RAM hold the stack and the variables of the earlier stages at every start.
 *           The running firmware may use them, but not for what has to survive a reset (KW_RETAINED of kw/linker.h).
 * \~korean  @brief 부팅할 때마다 이전 단계의 스택과 변수가 데이터 RAM 끝부분에 놓인다.
 *           실행 중인 펌웨어가 이 영역을 써도 되지만 리셋 뒤에도 유지할 데이터(kw/linker.h의 KW_RETAINED)는 두면 안 된다.
 */
#define KW_BOOT_LOADER_DATA_SIZE 4096

/**
 * \~english @brief kw_boot_req
 * \~korean  @brief kw_boot_req 요청
 */
#define KW_BOOT_REQ_MAGIC       0x3151524B              /**<
     * \~english @brief magic of a valid request
     * \~korean  @brief 유효한 요청의 매직 값
     */
#define KW_BOOT_REQ_TRY_BL1(s)  (s)                     /**<
     * \~english @brief start the loader in slot s = 1, 2 once
     * \~korean  @brief slot s = 1, 2의 로더를 한 번 부팅한다.
     */
#define KW_BOOT_REQ_TRY_FW(s)   (((s) - 2) << 2)        /**<
     * \~english @brief start the firmware in slot s = 3, 4 once
     * \~korean  @brief slot s = 3, 4의 펌웨어를 한 번 부팅한다.
     */
#define KW_BOOT_REQ_RECOVERY    0x00000010              /**<
     * \~english @brief wait for an image by stream instead of reading storage
     * \~korean  @brief 저장 장치를 읽지 않고 스트림으로 이미지가 오기를 기다린다.
     */
#define KW_BOOT_REQ_WDT(sec)    (((sec) & 0xFF) << 8)   /**<
     * \~english @brief watchdog of a trial start, 0..255 seconds, 0: none
     * \~korean  @brief 시험 부팅용 watchdog이다.
     *           범위는 0~255초이며 0은 사용하지 않는다.
     */
#define KW_BOOT_REQ_LOADER_BITS 0x0000FFFF              /**<
     * \~english @brief the bits that earlier stages act on
     * \~korean  @brief 이전 부팅 단계가 처리하는 비트
     */
#define KW_BOOT_REQ_NO_MODULES  0x00010000              /**<
     * \~english @brief for the firmware itself: start without modules
     * \~korean  @brief 펌웨어 자체에서 모듈 없이 시작하도록 한다.
     */
#define KW_BOOT_REQ_TRIAL_SENT  0x00020000              /**<
     * \~english @brief for the firmware itself: a trial was asked for
     * \~korean  @brief 펌웨어 자체에 시험 부팅 요청이 있었음을 알린다.
     */

/**
 * \~english @brief kw_boot_info.flags
 * \~korean  @brief kw_boot_info.flags 플래그
 */
#define KW_BOOT_F_REQ        0x01       /**<
     * \~english @brief a request was consumed
     * \~korean  @brief 요청을 처리했다.
     */
#define KW_BOOT_F_RECOVERY   0x02       /**<
     * \~english @brief recovery was asked for and has not been served
     * \~korean  @brief 복구 요청이 있었으나 아직 처리하지 않았다.
     */
#define KW_BOOT_F_WDT        0x04       /**<
     * \~english @brief a watchdog runs since before the jump: serve it or stop it
     * \~korean  @brief 점프 전부터 watchdog이 동작 중이므로 주기적으로 갱신하거나 멈춘다.
     */
#define KW_BOOT_F_BL1_SIG    0x08       /**<
     * \~english @brief the loader carried a signature that was accepted
     * \~korean  @brief 로더의 서명이 승인됐다.
     */
#define KW_BOOT_F_FW_SIG     0x10       /**<
     * \~english @brief so did this firmware
     * \~korean  @brief 이 펌웨어의 서명도 승인됐다.
     */
#define KW_BOOT_F_CLK        0x20       /**<
     * \~english @brief the clock tree is not that of the reset; clk_hz is valid
     * \~korean  @brief 클록 트리가 리셋 시점과 다르며 clk_hz가 유효하다.
     */

#ifndef __ASSEMBLER__
#include <stddef.h>
#include <stdint.h>

/**
 * \~english @brief kw_boot_info.medium: where the slots lie that bl1_slot and fw_slot name.
 * \~korean  @brief kw_boot_info.medium은 bl1_slot과 fw_slot이 가리키는 slot이 놓인 매체다.
 */
enum { KW_BOOT_MEDIUM_EMMC_BOOT = 1, KW_BOOT_MEDIUM_EMMC_USER, KW_BOOT_MEDIUM_NOR, KW_BOOT_MEDIUM_STREAM };
/**
 * \~english @brief kw_boot_info.bl1_how, fw_how: why that image was chosen.
 * \~korean  @brief kw_boot_info.bl1_how와 fw_how는 해당 이미지를 선택한 이유다.
 */
enum { KW_BOOT_HOW_NONE, KW_BOOT_HOW_CONFIRMED, KW_BOOT_HOW_TRIAL, KW_BOOT_HOW_LAST_RESORT, KW_BOOT_HOW_STREAM };
/**
 * \~english @brief kw_boot_info.reset: reason of the last reset.
 *           0x80 and above: specific to the chip.
 * \~korean  @brief kw_boot_info.reset은 직전 리셋의 원인이다.
 *           0x80 이상은 칩마다 다르다.
 */
enum { KW_BOOT_RESET_UNKNOWN, KW_BOOT_RESET_POWER, KW_BOOT_RESET_PIN, KW_BOOT_RESET_WATCHDOG, KW_BOOT_RESET_SOFTWARE,
       KW_BOOT_RESET_LOCKUP, KW_BOOT_RESET_BROWNOUT };

/**
 * \~english @brief What was started and how.
 *           Valid only if `version` is KW_BOOT_SHARE_VERSION and `crc` fits: a firmware that a debugger has loaded finds random
 *           bits here. `version` never moves in a later version of the contract.
 * \~korean  @brief 무엇을 어떻게 부팅했는지 기록한다.
 *           `version`이 KW_BOOT_SHARE_VERSION이고 `crc`가 맞을 때만 유효하다. 디버거로 로드한 펌웨어는 여기서 임의의 비트를 읽게
 *           된다. 이후 규약 버전에서도 `version`의 위치는 바뀌지 않는다.
 */
struct kw_boot_info {
    uint32_t version;                   /**<
         * \~english @brief KW_BOOT_SHARE_VERSION
         * \~korean  @brief KW_BOOT_SHARE_VERSION 값
         */
    uint32_t rom;                       /**<
         * \~english @brief chip id << 16 | version of the ROM
         * \~korean  @brief 칩 ID << 16 | ROM 버전
         */
    uint8_t  medium;                    /**<
         * \~english @brief KW_BOOT_MEDIUM_*
         * \~korean  @brief KW_BOOT_MEDIUM_* 값
         */
    uint8_t  reset;                     /**<
         * \~english @brief KW_BOOT_RESET_*
         * \~korean  @brief KW_BOOT_RESET_* 값
         */
    uint8_t  cores;                     /**<
         * \~english @brief cores that the ROM knows: those it parks + 1
         * \~korean  @brief ROM이 아는 코어 수로 대기시킨 코어 수 + 1이다.
         */
    uint8_t  flags;                     /**<
         * \~english @brief KW_BOOT_F_*
         * \~korean  @brief KW_BOOT_F_* 플래그
         */
    uint8_t  bl1_slot, bl1_how;         /**<
         * \~english @brief 1, 2, or 0: no loader ran; KW_BOOT_HOW_*
         * \~korean  @brief 1 또는 2다.
         *           0은 로더를 실행하지 않았다는 뜻이다. 방식은 KW_BOOT_HOW_*다.
         */
    uint8_t  fw_slot, fw_how;           /**<
         * \~english @brief 3, 4, or 0: by stream; KW_BOOT_HOW_*
         * \~korean  @brief 3 또는 4다.
         *           0은 스트림으로 부팅했다는 뜻이다. 방식은 KW_BOOT_HOW_*다.
         */
    uint8_t  reject[4];                 /**<
         * \~english @brief why slot 1..4 was not started
         * \~korean  @brief slot 1~4 각각을 부팅하지 않은 이유
         */
    uint32_t bl1_version;               /**<
         * \~english @brief 0: no loader ran
         * \~korean  @brief 0이면 로더를 실행하지 않았다.
         */
    uint32_t clk_hz;                    /**<
         * \~english @brief CPU clock at the jump, 0: unknown
         * \~korean  @brief 점프 시점 CPU 클록이다.
         *           0이면 알 수 없다.
         */
    uint32_t crc;                       /**<
         * \~english @brief CRC-32 (kw/crc.h) of the 28 bytes before
         * \~korean  @brief 앞 28바이트의 CRC-32(kw/crc.h)
         */
};

/**
 * \~english @brief What the firmware asks of the next start.
 *           Valid only with the magic and check == ~cmd.
 * \~korean  @brief 펌웨어가 다음 부팅에 요청하는 내용이다.
 *           매직 값이 맞고 check == ~cmd일 때만 유효하다.
 */
struct kw_boot_req {
    uint32_t magic;                     /**<
         * \~english @brief KW_BOOT_REQ_MAGIC
         * \~korean  @brief KW_BOOT_REQ_MAGIC 값
         */
    uint32_t cmd;                       /**<
         * \~english @brief KW_BOOT_REQ_*
         * \~korean  @brief KW_BOOT_REQ_* 요청 비트
         */
    uint32_t check;                     /**<
         * \~english @brief ~cmd
         * \~korean  @brief cmd의 비트 반전값 ~cmd
         */
};

/**
 * \~english @brief Release of one parked core.
 *           The core reads cmd until it is KW_BOOT_STOP, then writes KW_BOOT_SEEN into ack until cmd is KW_BOOT_GO, then jumps to
 *           `entry` with its number as the first argument, interrupts masked, without a stack. Core 0
 *           (kw_arch_start_secondaries()) writes ack = 0 and STOP, waits for SEEN, writes entry and GO. So a word that an earlier
 *           boot has left in RAM starts no core.
 * \~korean  @brief 대기 중인 코어 하나를 풀어 준다.
 *           해당 코어는 cmd가 KW_BOOT_STOP이 될 때까지 읽고, 이후 cmd가 KW_BOOT_GO가 될 때까지 ack에 KW_BOOT_SEEN을 쓴다. 그런
 *           다음 자기 번호를 첫 인자로 넘기며 인터럽트를 마스킹한 채 스택 없이 `entry`로 점프한다. 코어
 *           0(kw_arch_start_secondaries())은 ack = 0과 STOP을 쓰고 SEEN을 기다린 뒤 entry와 GO를 쓴다. 따라서 이전 부팅이 RAM에
 *           남긴 워드로는 코어가 시작되지 않는다.
 */
struct kw_boot_gate {
    volatile uint32_t cmd;              /**<
         * \~english @brief by core 0: KW_BOOT_STOP, KW_BOOT_GO
         * \~korean  @brief 코어 0이 KW_BOOT_STOP과 KW_BOOT_GO를 쓴다.
         */
    volatile uint32_t ack;              /**<
         * \~english @brief by the core of the gate: KW_BOOT_SEEN; cleared by core 0
         * \~korean  @brief 이 게이트의 코어가 KW_BOOT_SEEN을 쓰고 코어 0이 지운다.
         */
    volatile uint32_t entry;            /**<
         * \~english @brief address to jump to while cmd is KW_BOOT_GO; bit 0 set on a Cortex-M
         * \~korean  @brief cmd가 KW_BOOT_GO일 때 점프할 주소다.
         *           Cortex-M은 비트 0을 켠다.
         */
};

struct kw_boot_share {
    volatile uint32_t vectors;          /**<
         * \~english @brief 0: the ROM handles exceptions itself, else address of the running image's table, which is indexed by
         *           the exception number.
         *           One word for all cores
         * \~korean  @brief 0이면 ROM이 직접 예외를 처리한다.
         *           그 외에는 실행 이미지의 테이블 주소이며 예외 번호로 항목을 찾는다. 모든 코어가 워드 하나를 공유한다.
         */
    struct kw_boot_info info;
    struct kw_boot_req req;
#if KW_BOOT_NUM_CPUS > 1
    struct kw_boot_gate gate[KW_BOOT_NUM_CPUS - 1];
#endif
};
_Static_assert(sizeof(struct kw_boot_info) == 32 && sizeof(struct kw_boot_req) == 12 &&
               sizeof(struct kw_boot_gate) == KW_BOOT_GATE_SIZE && offsetof(struct kw_boot_share, info) == 4 &&
               offsetof(struct kw_boot_share, req) == 36 && sizeof(struct kw_boot_share) <= KW_BOOT_SHARE_SIZE,
               "the shared block is a data format: no member may move");
#if KW_BOOT_NUM_CPUS > 1
_Static_assert(offsetof(struct kw_boot_share, gate) == KW_BOOT_GATE_OFFSET, "the gates begin at KW_BOOT_GATE_OFFSET");
#endif

/**
 * \~english @brief The block.
 *           Boot code of core 0; afterwards read only, but for the request. With a data cache, a request reaches the next start
 *           only after kw_arch_dcache_clean().
 * \~korean  @brief 코어 0의 부팅 코드가 사용하는 블록이다.
 *           이후에는 요청을 제외한 나머지가 읽기 전용이다. 데이터 캐시가 있으면 kw_arch_dcache_clean()을 호출해야 요청이 다음
 *           부팅에 전달된다.
 */
#define KW_BOOT_SHARE ((struct kw_boot_share *)(uintptr_t)KW_BOOT_SHARE_BASE)
#endif /* !__ASSEMBLER__ / __ASSEMBLER__가 아닌 경우 */
#endif /* KW_BOOT_SHARE_H / KW_BOOT_SHARE_H 헤더 가드 끝. */
