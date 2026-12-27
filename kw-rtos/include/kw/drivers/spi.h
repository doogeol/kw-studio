/**
 * @file
 * \~english @brief Class "spi" (KW_CLASS_SPI): controllers of a serial bus with a clock, two data lines and a chip select per
 *           device; for memory chips also two or four data lines.
 *
 *           Consumers call kw_spi_transfer() and its companions, or kw_spi_mem() for the commands of a memory chip. The class
 *           core (drivers/spi/spi_core.c) takes the lock of the bus and tests the state of the controller. A controller driver
 *           fills in struct kw_spi_ops and has struct kw_spi_bus as the first member of its data.
 *
 *           THE CHIP SELECT OF A FLASH IS CLOSED. The devicetree says which lines belong to a node of class "flash", enabled or
 *           not. Every call below refuses such a line with KW_EPERM, and nothing is sent: a flash is reached through its driver
 *           only (kw/drivers/flash.h; kw_flash_cmd() for a command that the class does not have). Behind that the controller
 *           driver looks once more, at the word that goes to the hardware (KW_SPI_ISSUE): what gets there on another way is a
 *           trip (kw/guard.h).
 *
 *           Contexts: "thread" is a thread with interrupts enabled that holds no spinlock, "boot" the time before the scheduler
 *           starts.
 * \~korean  @brief 직렬 버스 컨트롤러 클래스 "spi"(KW_CLASS_SPI).
 *           버스에는 클록, 데이터 선 두 개, 장치별 칩 선택선이 있다. 메모리 칩은 데이터 선 두 개나 네 개도 쓴다. 사용자는
 *           kw_spi_transfer()와 관련 함수를 호출한다. 메모리 칩의 명령에는 kw_spi_mem()을 쓴다. 클래스
 *           코어(drivers/spi/spi_core.c)가 버스 락을 잡고 컨트롤러 상태를 검사한다. 컨트롤러 드라이버는 struct kw_spi_ops를
 *           채우며 데이터의 첫 멤버는 struct kw_spi_bus다. 플래시의 칩 선택선은 직접 쓸 수 없다. devicetree는 노드 활성화 여부와
 *           관계없이 "flash" 클래스에 속한 선을 지정한다. 아래 모든 호출은 해당 선을 KW_EPERM으로 거부하며 아무것도 보내지
 *           않는다. 플래시는 전용 드라이버(kw/drivers/flash.h)로만 접근한다. 클래스에 없는 명령은 kw_flash_cmd()를 쓴다. 그 뒤
 *           컨트롤러 드라이버가 하드웨어에 쓸 워드를 한 번 더 확인한다(KW_SPI_ISSUE). 다른 경로로 도달하면 보호 장치가
 *           발동한다(kw/guard.h). "스레드"는 인터럽트를 켜고 스핀락을 잡지 않은 스레드다. "부팅"은 스케줄러가 시작하기 전이다.
 */
#ifndef KW_DRIVERS_SPI_H
#define KW_DRIVERS_SPI_H

#include <kw/device.h>
#include <kw/drv_os.h>
#include <kw/linker.h>

/**
 * \~english @brief How to talk to one device of the bus: 8 bytes.
 *           A controller compares the CONTENTS with what it last programmed, so the object may live anywhere, also on the stack,
 *           and may change between two transfers.
 * \~korean  @brief 버스 장치 하나의 통신 설정.
 *           8바이트다. 컨트롤러가 직전 설정과 내용을 비교하므로 스택을 포함해 어디에나 객체를 둘 수 있고 전송 사이에 바꿔도 된다.
 */
struct kw_spi_config {
    uint32_t hz;                    /**<
         * \~english @brief highest clock rate the device takes, not 0; the controller uses the highest it can make that is not
         *           above it
         * \~korean  @brief 장치가 받는 최대 클록 속도.
         *           0이 아니어야 하며 컨트롤러는 이 값 이하에서 낼 수 있는 최고 속도를 쓴다.
         */
    uint8_t  mode;                  /**<
         * \~english @brief KW_SPI_CPHA | KW_SPI_CPOL | KW_SPI_CS_HIGH | KW_SPI_LSB_FIRST
         * \~korean  @brief KW_SPI_CPHA | KW_SPI_CPOL | KW_SPI_CS_HIGH | KW_SPI_LSB_FIRST 조합
         */
    uint8_t  bits;                  /**<
         * \~english @brief bits in a word: 8; 16 and 32 if the controller can
         * \~korean  @brief 워드당 8비트.
         *           컨트롤러가 지원하면 16비트와 32비트도 가능
         */
    uint8_t  cs;                    /**<
         * \~english @brief chip select line of the controller, from 0
         * \~korean  @brief 컨트롤러의 칩 선택선 번호.
         *           0부터 시작한다.
         */
    uint8_t  reserved;              /**<
         * \~english @brief 0
         * \~korean  @brief 값은 0
         */
};
/**
 * \~english @brief Bits of kw_spi_config.mode.
 * \~korean  @brief kw_spi_config.mode의 비트
 */
#define KW_SPI_CPHA      0x01u      /**<
     * \~english @brief sample on the second clock edge
     * \~korean  @brief 두 번째 클록 에지에서 샘플링한다.
     */
#define KW_SPI_CPOL      0x02u      /**<
     * \~english @brief the clock idles high
     * \~korean  @brief 유휴 상태의 클록은 high다.
     */
#define KW_SPI_MODE_0    0x00u      /**<
     * \~english @brief CPOL 0, CPHA 0
     * \~korean  @brief CPOL 0, CPHA 0 설정
     */
#define KW_SPI_MODE_3    0x03u      /**<
     * \~english @brief CPOL 1, CPHA 1
     * \~korean  @brief CPOL 1, CPHA 1 설정
     */
#define KW_SPI_CS_HIGH   0x04u      /**<
     * \~english @brief the chip select is active high
     * \~korean  @brief 칩 선택선이 high일 때 활성화한다.
     */
#define KW_SPI_LSB_FIRST 0x08u      /**<
     * \~english @brief the lowest bit of a word goes first
     * \~korean  @brief 워드의 최하위 비트부터 보낸다.
     */

/**
 * \~english @brief One buffer of a transfer: 12 bytes.
 *           `len` bytes are clocked out and in at the same time.
 * \~korean  @brief 전송 버퍼 하나.
 *           12바이트다. 클록에 맞춰 `len`바이트를 동시에 송수신한다.
 */
struct kw_spi_buf {
    const void *tx;                 /**<
         * \~english @brief NULL: send 0xFF
         * \~korean  @brief NULL이면 0xFF를 보낸다.
         */
    void       *rx;                 /**<
         * \~english @brief NULL: discard what comes in
         * \~korean  @brief NULL이면 수신 데이터를 버린다.
         */
    uint32_t    len;                /**<
         * \~english @brief bytes, not 0; a multiple of the word size; words in the byte order of the CPU
         * \~korean  @brief 바이트 수.
         *           0이 아닌 워드 크기의 배수다. 워드는 CPU의 바이트 순서를 따른다.
         */
};

/**
 * \~english @brief One command of a memory chip in one chip-select cycle: 16 bytes, on the stack of the caller.
 * \~korean  @brief 칩 선택 주기 한 번에 보낼 메모리 칩 명령 하나.
 *           호출자 스택에 두는 16바이트다.
 */
struct kw_spi_mem_op {
    uint8_t  opcode;                /**<
         * \~english @brief always on one line
         * \~korean  @brief 항상 한 선을 쓴다.
         */
    uint8_t  addr_len;              /**<
         * \~english @brief address bytes: 0, 3 or 4
         * \~korean  @brief 주소 바이트 수(0, 3 또는 4)
         */
    uint8_t  dummy;                 /**<
         * \~english @brief clocks between address and data, mode clocks included.
         *           The lines of the address phase are driven high for at least the first two (a mode byte reads FFh), then high
         *           or released
         * \~korean  @brief 주소와 데이터 사이의 클록 수.
         *           모드 클록도 포함한다. 주소 단계에 쓴 선은 처음 두 클록 이상 high로 구동하고(모드 바이트는 FFh로 읽힘) 그
         *           뒤에는 high로 유지하거나 놓는다.
         */
    uint8_t  flags;                 /**<
         * \~english @brief KW_SPI_MEM_*; bits 6 and 7 belong to the caller: a controller ignores them
         * \~korean  @brief KW_SPI_MEM_* 값.
         *           비트 6과 7은 호출자용이며 컨트롤러가 무시한다.
         */
    uint32_t addr;                  /**<
         * \~english @brief most significant byte first on the bus
         * \~korean  @brief 버스에서 최상위 바이트부터 보낸다.
         */
    void    *data;                  /**<
         * \~english @brief where the data go; with KW_SPI_MEM_OUT where they come from, and nothing is written there: a constant
         *           buffer needs a cast
         * \~korean  @brief 데이터를 받을 곳.
         *           KW_SPI_MEM_OUT이면 여기서 보내며 이곳에 쓰지 않으므로 상수 버퍼에는 캐스트가 필요하다.
         */
    uint32_t len;                   /**<
         * \~english @brief data bytes; 0: no data phase
         * \~korean  @brief 데이터 바이트 수.
         *           0이면 데이터 단계가 없다.
         */
};
/**
 * \~english @brief Bits of kw_spi_mem_op.flags.
 * \~korean  @brief kw_spi_mem_op.flags의 비트
 */
#define KW_SPI_MEM_ADDR_2 0x01u     /**<
     * \~english @brief address and dummy phase on 2 lines;
     * \~korean  @brief 주소와 더미 단계에서 2선 사용
     */
#define KW_SPI_MEM_ADDR_4 0x02u     /**<
     * \~english @brief ...
     *           on 4; neither: on 1
     * \~korean  @brief 4선 사용.
     *           둘 다 아니면 1선 사용
     */
#define KW_SPI_MEM_DATA_2 0x04u     /**<
     * \~english @brief data phase on 2 lines;
     * \~korean  @brief 데이터 단계에서 2선 사용
     */
#define KW_SPI_MEM_DATA_4 0x08u     /**<
     * \~english @brief ...
     *           on 4; neither: on 1
     * \~korean  @brief 4선 사용.
     *           둘 다 아니면 1선 사용
     */
#define KW_SPI_MEM_LINES  0x0Fu     /**<
     * \~english @brief all four: 0 means one line everywhere
     * \~korean  @brief 네 비트가 모두 0이면 전체 단계에 한 선만 쓴다.
     */
#define KW_SPI_MEM_OUT    0x10u     /**<
     * \~english @brief the data go to the device; else they are read from it
     * \~korean  @brief 장치로 데이터를 보낸다.
     *           아니면 장치에서 읽는다.
     */
#define KW_SPI_MEM_CHECK  0x20u     /**<
     * \~english @brief touch nothing: KW_OK if this controller can run exactly this command with this configuration, else
     *           KW_ENOTSUP.
     *           `data` may be NULL
     * \~korean  @brief 아무것도 건드리지 않는다.
     *           이 설정으로 이 명령을 정확히 실행할 수 있으면 KW_OK, 아니면 KW_ENOTSUP이다. `data`는 NULL이어도 된다.
     */

/**
 * \~english @brief Operations of a controller driver.
 *           The mandatory one comes first: "mandatory-ops": 1 in classes.json. New operations are appended; none is ever removed,
 *           moved or made to depend on an option. The core calls both with the lock of the bus held, thread or boot. Nobody else
 *           calls them: on a bus with a flash they refuse a caller without the lock (KW_SPI_HELD).
 * \~korean  @brief 컨트롤러 드라이버의 연산.
 *           필수 연산이 맨 앞이다(classes.json의 "mandatory-ops"는 1). 새 연산은 뒤에 붙인다. 기존 연산을 지우거나 옮기거나
 *           옵션에 종속시키지 않는다. 코어는 스레드나 부팅 중에 버스 락을 잡고 두 연산을 호출한다. 다른 곳에서는 호출하지 않는다.
 *           플래시가 있는 버스에서는 락 없는 호출을 거부한다(KW_SPI_HELD).
 */
struct kw_spi_ops {
    /**
     * \~english @brief Mandatory.
     *           Programs the controller for cfg if it differs from what is programmed (with the chip select released), asserts
     *           the chip select of cfg, exchanges bufs[0 .. n - 1] back to back and releases the chip select, also after an
     *           error. No other line may move: a controller with one bit of polarity for all of them would select a flash beside
     *           the device and answers KW_SPI_CS_HIGH with KW_ENOTSUP if its flash_cs is not 0. KW_OK; KW_ENOTSUP: word size,
     *           mode or chip select that the controller lacks; KW_EINVAL: hz is 0 or below what it can make; KW_ETIMEOUT: the
     *           controller did not finish a word; KW_EPERM, KW_EGUARD: KW_SPI_HELD(), KW_SPI_ISSUE().
     * \~korean  @brief 필수 연산.
     *           현재 설정과 cfg가 다르면 칩 선택선을 놓은 상태에서 컨트롤러를 설정한다. cfg의 칩 선택선을 활성화하고 bufs[0 .. n
     *           - 1]을 연속으로 주고받은 뒤 선택선을 놓는다. 오류가 나도 놓는다. 다른 선은 바뀌면 안 된다. 모든 선이 극성 비트
     *           하나를 공유하는 컨트롤러는 대상 장치와 함께 플래시까지 선택할 수 있어 flash_cs가 0이 아니면 KW_SPI_CS_HIGH를
     *           KW_ENOTSUP으로 거부한다. 성공은 KW_OK, 지원하지 않는 워드 크기, 모드, 칩 선택선은 KW_ENOTSUP이다. hz가 0이거나
     *           가능한 최저 속도 미만이면 KW_EINVAL, 한 워드를 마치지 못했으면 KW_ETIMEOUT이다. KW_EPERM과 KW_EGUARD는
     *           KW_SPI_HELD(), KW_SPI_ISSUE()를 참고한다.
     */
    int (*transfer)(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n);
    /**
     * \~english @brief Optional (NULL).
     *           One chip-select cycle for op; configuration, time-outs and results as transfer. A driver that has it runs every
     *           command on one line with 0, 3 or 4 address bytes and 0 or 8 dummy clocks. A controller that runs nothing but
     *           memory commands answers KW_ENOTSUP in transfer.
     * \~korean  @brief 선택 사항(NULL).
     *           op 하나를 칩 선택 주기 한 번에 실행한다. 설정, 시간 제한, 결과는 transfer와 같다. 지원하는 드라이버는 주소가 0, 3
     *           또는 4바이트이고 더미 클록이 0 또는 8인 모든 단일 선 명령을 실행한다. 메모리 명령만 실행하는 컨트롤러의
     *           transfer는 KW_ENOTSUP을 반환한다.
     */
    int (*mem)(const struct kw_device *dev, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);
};

/**
 * \~english @brief Class part of a bus: the FIRST member of struct <driver>_data of every controller driver.
 * \~korean  @brief 버스에서 클래스가 관리하는 부분.
 *           모든 컨트롤러 드라이버의 struct <driver>_data 첫 멤버다.
 */
struct kw_spi_bus {
    kw_drv_mutex_t lock;            /**<
         * \~english @brief one transfer, or one locked sequence, at a time; recursive
         * \~korean  @brief 한 번에 전송 한 건 또는 락으로 묶은 연속 전송 하나만 허용한다.
         *           재귀 잠금이다.
         */
    struct kw_spi_config cur;       /**<
         * \~english @brief CONTENTS of the configuration that the hardware is programmed for; hz 0: none
         * \~korean  @brief 하드웨어에 적용한 설정 내용.
         *           hz가 0이면 없음
         */
};

/**
 * \~english @brief For the operations of a controller driver: returns 1 if cfg differs in any member from the configuration that
 *           was applied last, and remembers it then, else 0.
 *           cfg->hz is not 0. The lock of the bus is held.
 * \~korean  @brief 컨트롤러 드라이버의 연산에서 사용한다.
 *           cfg의 멤버가 하나라도 직전 설정과 다르면 cfg를 기억하고 1을 반환한다. 같으면 0이다. cfg->hz는 0이 아니다. 버스 락을
 *           잡은 상태다.
 */
static inline int kw_spi_cfg_is_new(struct kw_spi_bus *b, const struct kw_spi_config *cfg)
{
    if (b->cur.hz == cfg->hz && b->cur.mode == cfg->mode && b->cur.bits == cfg->bits && b->cur.cs == cfg->cs)
        return 0;
    b->cur = *cfg;
    return 1;
}
/**
 * \~english @brief The hardware has lost its settings (start, resume) or refused the last configuration: the next transfer
 *           programs it again.
 *           The lock of the bus is held, or nobody uses the bus yet.
 * \~korean  @brief 하드웨어가 시작이나 절전 복귀 때 설정을 잃었거나 마지막 설정을 거부했다.
 *           다음 전송에서 다시 설정한다. 버스 락을 잡았거나 아직 아무도 버스를 쓰지 않는 상태다.
 */
static inline void kw_spi_cfg_forget(struct kw_spi_bus *b) { b->cur.hz = 0u; }

/* ---- what a controller driver calls ---------------------------------------------------------------
 * 컨트롤러 드라이버가 호출하는 함수 */
/**
 * \~english @brief KW_SPI_LIFE(any, dev, flash_cs, what): the first question of probe() and resume(), with KW_SPI_LIFE_START, and
 *           of suspend() and remove(), with KW_SPI_LIFE_STOP; any and flash_cs as for KW_SPI_ISSUE().
 *           Is it the driver core that calls? Somebody who has found the function in dev->drv would set the controller back under
 *           a command of the flash: the chip select falls, and the chip takes the data that follow for a new command. KW_OK, also
 *           on a bus without a flash; KW_EGUARD: this device is not being started, or stopped, now: a trip (kw/guard.h) with
 *           `what` in the place of the chip select. The driver returns it and has touched nothing, no clock either. Any context.
 * \~korean  @brief KW_SPI_LIFE(any, dev, flash_cs, what)는 probe()와 resume()에서 KW_SPI_LIFE_START로, suspend()와 remove()에서
 *           KW_SPI_LIFE_STOP으로 가장 먼저 검사한다.
 *           any와 flash_cs는 KW_SPI_ISSUE()와 같다. 드라이버 코어가 호출했는지 확인한다. 누군가 dev->drv에서 함수를 찾아 플래시
 *           명령 도중 컨트롤러를 초기화하면 칩 선택선이 내려가고 칩이 이어지는 데이터를 새 명령으로 받아들인다. 정상은 KW_OK이며
 *           플래시가 없는 버스도 같다. 장치를 시작하거나 정지하는 중이 아니면 칩 선택선 대신 `what`을 기록해 보호
 *           장치(kw/guard.h)가 발동하고 KW_EGUARD가 된다. 드라이버는 클록을 포함해 아무것도 건드리지 않고 이 값을 반환한다. 어느
 *           문맥에서나 호출할 수 있다.
 */
#define KW_SPI_LIFE_START   0x102u
#define KW_SPI_LIFE_STOP    0x103u
/**
 * \~english @brief KW_SPI_HELD(any, dev, flash_cs, cs): the first check of a caller, in EVERY operation of struct kw_spi_ops,
 *           before the set-up and the first register write.
 *           Arguments as KW_SPI_ISSUE(), cs: cfg->cs. On a bus with a flash the lock is what keeps the chip select of one command
 *           apart from the bytes of another: whoever comes in without it, also for a line that is free, can be overtaken by the
 *           driver of the flash and then sends his bytes to the flash, or ends a command of that driver in the middle. KW_OK: the
 *           calling thread holds the bus, or the bus has no flash; KW_EPERM: it does not, or this is an interrupt handler;
 *           KW_EGUARD: the same, and cs belongs to a flash: a trip (kw/guard.h). Nothing has been touched. Costs nothing with any
 *           == 0.
 * \~korean  @brief KW_SPI_HELD(any, dev, flash_cs, cs)는 struct kw_spi_ops의 모든 연산에서 설정이나 첫 레지스터 쓰기에 앞서
 *           호출자를 검사한다.
 *           인자는 KW_SPI_ISSUE()와 같고 cs는 cfg->cs다. 플래시가 있는 버스에서는 락이 한 명령의 칩 선택과 다른 명령의 바이트가
 *           섞이는 것을 막는다. 비어 있는 선이라도 락 없이 들어오면 플래시 드라이버가 앞질러 자기 바이트를 플래시에 보내거나
 *           플래시 명령을 중간에 끊을 수 있다. 호출 스레드가 버스를 잡았거나 플래시가 없으면 KW_OK다. 락이 없거나 인터럽트
 *           핸들러이면 KW_EPERM이다. 이때 cs까지 플래시 선이면 보호 장치(kw/guard.h)가 발동해 KW_EGUARD가 된다. 아무것도 건드리지
 *           않았다. any == 0이면 비용이 없다.
 */
/**
 * \~english @brief KW_SPI_ISSUE(any, dev, flash_cs, cs_out): the last check of a chip select, in EVERY operation of struct
 *           kw_spi_ops: behind the set-up and before the first register write that asserts a line or starts a command.
 *           Where the set-up writes the number to the hardware, also in front of that write. The word that was checked is the
 *           word that is written: a driver that writes the number again later in the operation keeps the checked word in a local
 *           variable and does not read its data once more.
 *             any       <DRV>_ANY_FLASH_CS of kw/dtcfg/<drv>.h
 *             flash_cs  the member of type "flash-cs" of the configuration, which every binding of an SPI controller has
 *           cs_out    the number of the line as the hardware takes it, 0 to 7, read from the word that the driver writes, not
 *                     from cfg KW_OK; KW_EGUARD: the line belongs to a flash, and the caller is not its driver inside a command:
 *                     a trip (kw/guard.h). The driver returns it, with every line released. The configuration in force is
 *                     forgotten then (kw_spi_cfg_forget()). Costs nothing with any == 0. A loadable driver has no check: the
 *                     generator refuses a flash on its bus.
 * \~korean  @brief KW_SPI_ISSUE(any, dev, flash_cs, cs_out)는 struct kw_spi_ops의 모든 연산에서 칩 선택선을 마지막으로 검사한다.
 *           설정 뒤 선택선을 활성화하거나 명령을 시작하는 첫 레지스터 쓰기 전에 검사한다. 설정 중에 하드웨어에 번호를 쓴다면 그
 *           직전에도 검사한다. 검사한 워드를 그대로 써야 한다. 연산 도중 번호를 다시 쓸 드라이버는 검사한 워드를 지역 변수에
 *           보관하고 자체 데이터를 다시 읽지 않는다. any는 kw/dtcfg/<drv>.h의 <DRV>_ANY_FLASH_CS다. flash_cs는 모든 SPI 컨트롤러
 *           바인딩에 있는 설정의 "flash-cs" 형식 멤버다. cs_out은 하드웨어가 받는 선 번호(0~7)로, cfg 대신 드라이버가 쓸 워드에서
 *           읽는다. 정상은 KW_OK다. 플래시의 선인데 해당 드라이버의 명령 안에서 호출한 것이 아니면 보호 장치(kw/guard.h)가 발동해
 *           KW_EGUARD가 된다. 드라이버는 모든 선을 놓고 이 값을 반환한다. 현재 설정도 잊는다(kw_spi_cfg_forget()). any == 0이면
 *           비용이 없다. 적재형 드라이버에는 이 검사가 없으므로 생성기가 그 버스에 플래시를 허용하지 않는다.
 */
#ifdef KW_MODULE_BUILD
#define KW_SPI_LIFE(any, dev, flash_cs, what)       ((void)(flash_cs), KW_OK)
#define KW_SPI_HELD(any, dev, flash_cs, cs)         ((void)(flash_cs), (void)(cs), KW_OK)
#define KW_SPI_ISSUE(any, dev, flash_cs, cs_out)    ((void)(flash_cs), (void)(cs_out), KW_OK)
#else
#define KW_SPI_LIFE(any, dev, flash_cs, what)       KW_SPI_LIFE_(any, dev, flash_cs, what)
#define KW_SPI_LIFE_(any, dev, flash_cs, what)      KW_SPI_LIFE_##any(dev, flash_cs, what)
#define KW_SPI_LIFE_0(dev, flash_cs, what)          ((void)(flash_cs), KW_OK)
#define KW_SPI_LIFE_1(dev, flash_cs, what)          ((flash_cs) == 0u ? KW_OK : kw_spi_life(dev, what))
#define KW_SPI_HELD(any, dev, flash_cs, cs)         KW_SPI_HELD_(any, dev, flash_cs, cs)
#define KW_SPI_HELD_(any, dev, flash_cs, cs)        KW_SPI_HELD_##any(dev, flash_cs, cs)
#define KW_SPI_HELD_0(dev, flash_cs, cs)            ((void)(flash_cs), (void)(cs), KW_OK)
#define KW_SPI_HELD_1(dev, flash_cs, cs)            kw_spi_held(dev, flash_cs, cs)
#define KW_SPI_ISSUE(any, dev, flash_cs, cs_out)    KW_SPI_ISSUE_(any, dev, flash_cs, cs_out)
#define KW_SPI_ISSUE_(any, dev, flash_cs, cs_out)   KW_SPI_ISSUE_##any(dev, flash_cs, cs_out)
#define KW_SPI_ISSUE_0(dev, flash_cs, cs_out)       ((void)(flash_cs), (void)(cs_out), KW_OK)
#define KW_SPI_ISSUE_1(dev, flash_cs, cs_out)       kw_spi_issue(dev, flash_cs, cs_out)
/**
 * \~english @brief Private: KW_SPI_LIFE() for a bus with a flash, and the cold halves of KW_SPI_HELD(), for a caller without the
 *           lock, and of KW_SPI_ISSUE(), for the line of a flash.
 * \~korean  @brief 내부용.
 *           플래시가 있는 버스의 KW_SPI_LIFE(), 락 없는 호출을 처리하는 KW_SPI_HELD()와 플래시 선을 처리하는 KW_SPI_ISSUE()의
 *           드물게 실행되는 부분이다.
 */
int kw_spi_life(const struct kw_device *bus, uint32_t what);
int kw_spi_not_held(const struct kw_device *bus, uint32_t flash_cs, uint32_t cs);
int kw_spi_pass(const struct kw_device *bus, uint32_t cs);
/**
 * \~english @brief Only the answer "it is mine" matters, and that one only the caller itself can change.
 *           Before the scheduler starts there is no thread, the owner of every mutex is NULL, too, and nobody can come in
 *           between.
 * \~korean  @brief 호출자 자신이 소유한 경우만 중요하며 그 결과는 자신만 바꿀 수 있다.
 *           스케줄러 시작 전에는 스레드가 없고 모든 mutex 소유자도 NULL이며 아무도 끼어들 수 없다.
 */
static inline __attribute__((always_inline)) int kw_spi_held(const struct kw_device *dev, uint32_t flash_cs, uint32_t cs)
{
    const struct kw_spi_bus *b = dev->data;

    return flash_cs == 0u || (b->lock.owner == kw_thread_self() && !kw_is_in_isr()) ? KW_OK : kw_spi_not_held(dev, flash_cs, cs);
}
static inline int kw_spi_issue(const struct kw_device *dev, uint32_t flash_cs, uint32_t cs)
{
    return (flash_cs >> (cs & 7u) & 1u) == 0u ? KW_OK : kw_spi_pass(dev, cs);
}
#endif
/**
 * \~english @brief Initialises the class part of the bus: the lock, and no configuration is in force.
 *           For probe(), behind KW_SPI_LIFE(). On a bus with a flash that is not being started it does nothing but trip: whoever
 *           holds the lock would lose it. Thread or boot.
 * \~korean  @brief 버스의 클래스 부분을 초기화한다.
 *           락을 준비하고 적용된 설정이 없는 상태로 만든다. probe()에서 KW_SPI_LIFE() 다음에 호출한다. 플래시가 있는 버스가 시작
 *           중이 아니면 기존 소유자가 락을 잃게 되므로 보호 장치만 발동한다. 스레드나 부팅 중에 호출한다.
 */
void kw_spi_bus_init(const struct kw_device *dev);
/**
 * \~english @brief Waits for the running transfer or locked sequence and keeps others out until kw_spi_bus_unlock().
 *           For suspend() and remove(): it does not ask for the state of the device. KW_OK; KW_EISR: not locked. The result must
 *           be used. Thread.
 * \~korean  @brief 진행 중인 전송이나 락으로 묶은 연속 전송을 기다리고 kw_spi_bus_unlock()까지 다른 접근을 막는다.
 *           suspend()와 remove()용이라 장치 상태를 확인하지 않는다. 성공은 KW_OK, KW_EISR이면 락을 잡지 못했다. 결과를 반드시
 *           확인한다. 스레드에서 호출한다.
 */
__attribute__((warn_unused_result)) int kw_spi_bus_lock(const struct kw_device *dev);
/**
 * \~english @brief Releases what kw_spi_bus_lock() took.
 *           Thread.
 * \~korean  @brief kw_spi_bus_lock()으로 잡은 락을 푼다.
 *           스레드에서 호출한다.
 */
void kw_spi_bus_unlock(const struct kw_device *dev);
#if KW_CFG_DRIVER_MODULES
/**
 * \~english @brief What a loadable controller driver calls instead of kw_driver_register(): same arguments, results and context.
 * \~korean  @brief 적재형 컨트롤러 드라이버가 kw_driver_register() 대신 호출한다.
 *           인자, 결과, 호출 문맥은 같다.
 */
int kw_spi_driver_register(const struct kw_driver *drv, uint32_t compat);
#endif

/* ---- for the users of a bus -----------------------------------------------------------------------
 * 버스 사용자용 */
/**
 * \~english @brief One chip-select cycle with `n` buffers.
 *           Takes the lock of the bus. KW_OK; KW_EINVAL: cfg or bufs NULL, cfg->hz 0, n 0, a buffer of length 0; KW_EPERM: the
 *           chip select belongs to a flash, use the functions of kw/drivers/flash.h; KW_ENODEV: the controller is not ready;
 *           KW_EISR: called where nothing may block; the results of the controller (struct kw_spi_ops). Thread or boot.
 * \~korean  @brief 버스 락을 잡고 칩 선택 주기 한 번에 버퍼 `n`개를 처리한다.
 *           성공은 KW_OK다. cfg나 bufs가 NULL이거나 cfg->hz, n, 버퍼 길이 중 하나가 0이면 KW_EINVAL이다. 선택선이 플래시용이면
 *           KW_EPERM이다. 이때는 kw/drivers/flash.h의 함수를 쓴다. 컨트롤러가 준비되지 않았으면 KW_ENODEV, 블록할 수 없는
 *           문맥이면 KW_EISR다. 컨트롤러의 결과(struct kw_spi_ops)도 반환한다. 스레드나 부팅 중에 호출한다.
 */
int kw_spi_transfer(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n);
/**
 * \~english @brief Keeps the bus for a sequence of transfers that nobody else may interleave; the chip select is released between
 *           them.
 *           The lock is recursive. KW_OK; KW_ENODEV or KW_EISR: not locked. The result must be used. Thread or boot.
 * \~korean  @brief 여러 전송 사이에 다른 호출이 끼어들지 못하게 버스를 잡는다.
 *           전송 사이에는 칩 선택선을 놓는다. 재귀 잠금이다. 성공은 KW_OK, KW_ENODEV나 KW_EISR이면 락을 잡지 못했다. 결과를
 *           반드시 확인한다. 스레드나 부팅 중에 호출한다.
 */
__attribute__((warn_unused_result)) int kw_spi_lock(const struct kw_device *bus);
/**
 * \~english @brief Releases what kw_spi_lock() took: once per successful lock.
 *           Thread or boot.
 * \~korean  @brief kw_spi_lock()이 성공한 횟수만큼 락을 푼다.
 *           스레드나 부팅 중에 호출한다.
 */
void kw_spi_unlock(const struct kw_device *bus);
/**
 * \~english @brief kw_spi_transfer() for the holder of kw_spi_lock(bus), without a round trip of the lock.
 *           Results as there, but never KW_ENODEV: the bus was ready when it was locked, and suspend and remove wait for the
 *           lock. KW_EPERM: the caller does not hold the bus, or the chip select belongs to a flash. Thread or boot.
 * \~korean  @brief kw_spi_lock(bus)을 잡은 채 락을 다시 잡고 푸는 과정 없이 쓰는 kw_spi_transfer()다.
 *           결과는 같지만 KW_ENODEV는 없다. 락을 잡았을 때 버스가 준비됐고 suspend와 remove는 락을 기다리기 때문이다. 버스를 잡지
 *           않았거나 플래시 선택선이면 KW_EPERM이다. 스레드나 부팅 중에 호출한다.
 */
int kw_spi_transfer_held(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_buf *bufs, uint32_t n);
/**
 * \~english @brief One command of a memory chip.
 *           Takes the lock of the bus. KW_OK; KW_ENOTSUP: number of lines, dummy clocks or address bytes that the controller
 *           cannot make; KW_EINVAL: cfg or op NULL, cfg->hz 0, more than 4 address bytes, an address that does not fit into 3
 *           when there are 3, data NULL with len != 0 and without KW_SPI_MEM_CHECK; KW_EPERM: the chip select belongs to a flash,
 *           also with KW_SPI_MEM_CHECK: kw_flash_cmd() sends a command to it; KW_ENODEV; KW_EISR; the results of the controller.
 *           For memory chips that are no flash (SRAM, FRAM, EEPROM) and have no driver. Thread or boot.
 * \~korean  @brief 버스 락을 잡고 메모리 칩 명령 하나를 실행한다.
 *           성공은 KW_OK다. 컨트롤러가 선 수, 더미 클록 수 또는 주소 바이트 수를 지원하지 않으면 KW_ENOTSUP이다. cfg나 op가
 *           NULL이거나 cfg->hz가 0이거나 주소가 4바이트를 넘거나 3바이트 명령에 주소가 들어가지 않거나 KW_SPI_MEM_CHECK 없이 len
 *           != 0인데 data가 NULL이면 KW_EINVAL이다. 플래시 선택선이면 KW_SPI_MEM_CHECK가 있어도 KW_EPERM이다. 플래시에는
 *           kw_flash_cmd()로 명령을 보낸다. KW_ENODEV, KW_EISR와 컨트롤러 결과도 반환한다. 드라이버가 없는 SRAM, FRAM, EEPROM 등
 *           플래시 이외의 메모리 칩에 쓴다. 스레드나 부팅 중에 호출한다.
 */
int kw_spi_mem(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);
/**
 * \~english @brief kw_spi_mem() for the holder of kw_spi_lock(bus): as kw_spi_transfer_held().
 *           KW_EPERM: the caller does not hold the bus, or the chip select belongs to a flash. Thread or boot.
 * \~korean  @brief kw_spi_lock(bus)을 잡은 쪽을 위한 kw_spi_mem()이며 kw_spi_transfer_held()와 같다.
 *           호출자가 버스를 잡지 않았거나 플래시 선택선이면 KW_EPERM이다. 스레드나 부팅 중에 호출한다.
 */
int kw_spi_mem_held(const struct kw_device *bus, const struct kw_spi_config *cfg, const struct kw_spi_mem_op *op);

/**
 * \~english @brief Sends tx_len bytes (at least 1), then receives rx_len bytes (may be 0), in one chip-select cycle.
 *           Results and contexts as kw_spi_transfer().
 * \~korean  @brief 칩 선택 주기 한 번에 tx_len바이트(최소 1)를 보내고 이어서 rx_len바이트(0도 가능)를 받는다.
 *           결과와 호출 문맥은 kw_spi_transfer()와 같다.
 */
static inline int kw_spi_write_then_read(const struct kw_device *bus, const struct kw_spi_config *cfg,
                                         const void *tx, uint32_t tx_len, void *rx, uint32_t rx_len)
{
    const struct kw_spi_buf bufs[2] = { { tx, NULL, tx_len }, { NULL, rx, rx_len } };

    return kw_spi_transfer(bus, cfg, bufs, rx_len != 0u ? 2u : 1u);
}

#endif /* KW_DRIVERS_SPI_H / KW_DRIVERS_SPI_H 헤더 가드 */
