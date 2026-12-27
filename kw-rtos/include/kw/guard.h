/**
 * @file
 * \~english @brief kw-rtos storage guard: what happens when the LAST check before an address leaves for a storage device refuses
 *           it.
 *
 *           Storage code checks a request several times, in different places and against different copies of the limit
 *           (kw/span.h):
 *
 *             L1  attach   the capacity, from two sources; it is stored plain and sealed        the device is refused
 *             L2  entry    first lines of a driver function, in the units of its caller         KW_EINVAL
 *             L3  window   partition, slot, file system: inside their own piece                 KW_EINVAL
 *             L4  issue    directly before the command, memcpy() or DMA start: what the device  KW_EGUARD will see, against the
 *                 sealed limit and that of the command format
 *
 *           The memory side of a transfer has three checks of its own:
 *
 *             M1  entry    the buffer of a read, kw_guard_dest()                                KW_EINVAL
 *             M2  map      kw_dma_map(): RAM that the device reaches, not the running code      KW_EINVAL: bounce buffer or PIO
 *             M3  issue    before the start of the bus master: the bytes that it was given      KW_EGUARD
 *
 *           A range check cannot help when the address is valid and what lies there starts the system. So some areas are closed
 *           for writing until somebody opens them on purpose: kw_guard_write() below. The driver asks between L2 and L4:
 *           KW_EPERM.
 *
 *           L4 or M3 meets a bad request only when a layer above it is broken or memory is corrupt. That is no mistake of a
 *           caller: it is a trip. The first one is kept, all are counted, and from then on every write and erase of all storage
 *           is refused until the next reset (KW_CFG_STORAGE_GUARD_LATCH); reads go on, so that the system can still report and be
 *           repaired.
 *
 *           Component guard. A set with storage code gets it by itself (cmake/kw_image.cmake). Needs no driver model and no
 *           kernel.
 * \~korean  @brief kw-rtos 저장 장치 보호 기능은 주소를 장치에 보내기 직전 마지막 검사에서 요청을 거부했을 때의 처리를 정한다.
 *           저장 코드는 위치마다 별도로 보관한 한곗값(kw/span.h)과 요청을 여러 번 대조한다. L1은 장치 연결 때 두 출처에서 용량을
 *           확인해 원본과 무결성 검사용 사본을 저장한다. 실패하면 장치를 거부한다. L2는 드라이버 함수 진입부에서 호출자 단위로
 *           검사하며 실패하면 KW_EINVAL이다. L3는 파티션, slot, 파일 시스템이 각자 할당된 범위를 지키는지 검사하며 실패하면
 *           KW_EINVAL이다. L4는 명령 실행, memcpy() 또는 DMA 시작 직전에 장치가 볼 값을 무결성 검사용 한곗값 및 명령 형식의
 *           한계와 대조한다. 실패하면 KW_EGUARD다. 전송의 메모리 쪽도 세 번 검사한다. M1은 진입 시 kw_guard_dest()로 읽기 버퍼를
 *           검사하며 실패하면 KW_EINVAL이다. M2는 kw_dma_map()에서 장치가 접근 가능한 RAM이며 실행 중인 코드가 아닌지 검사한다.
 *           KW_EINVAL이면 바운스 버퍼나 PIO를 쓴다. M3는 버스 마스터를 시작하기 직전에 전달된 바이트 범위를 검사하며 실패하면
 *           KW_EGUARD다. 주소가 유효해도 시스템 부팅에 쓰는 영역이면 범위 검사만으로 보호할 수 없다. 따라서 일부 영역은
 *           명시적으로 열기 전까지 쓰기를 막는다. 아래 kw_guard_write()를 참고한다. 드라이버가 L2와 L4 사이에서 검사하며 거부하면
 *           KW_EPERM이다. 잘못된 요청이 L4나 M3까지 왔다면 상위 계층이 고장 났거나 메모리가 손상된 경우다. 호출자의 실수가 아니라
 *           보호 기능이 작동한 것이다. 첫 작동 내용을 보관하고 전체 횟수를 세며 이후 다음 리셋까지 모든 저장 장치의 쓰기와
 *           지우기를 거부한다(KW_CFG_STORAGE_GUARD_LATCH). 시스템이 상태를 보고하고 복구할 수 있도록 읽기는 계속 허용한다. guard
 *           컴포넌트는 저장 코드가 있는 빌드 세트에 자동으로 포함된다(cmake/kw_image.cmake). 드라이버 모델이나 커널이 없어도
 *           된다.
 */
#ifndef KW_GUARD_H
#define KW_GUARD_H

#include <stdint.h>
#include <kw/kw_config.h>
#include <kw/kw_err.h>
#include <kw/span.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief Which check has tripped.
 *           The numbers stay: they may be read from a record of an older image.
 * \~korean  @brief 어떤 검사에서 보호 기능이 작동했는지 나타낸다.
 *           이전 이미지의 기록도 읽을 수 있도록 번호를 유지한다.
 */
#define KW_GUARD_SITE_NONE      0u
#define KW_GUARD_SITE_SEAL      1u  /**<
     * \~english @brief a sealed limit, or the kind of addresses of an eMMC, is broken; start, count: the request.
     *           Reads are refused, too
     * \~korean  @brief 무결성을 확인할 수 있게 저장한 한곗값이나 eMMC 주소 종류가 손상됐다.
     *           start와 count는 요청 값이다. 읽기도 거부한다.
     */
#define KW_GUARD_SITE_NOR       2u  /**<
     * \~english @brief drivers/flash/spi_nor.c; bytes
     * \~korean  @brief drivers/flash/spi_nor.c에서 바이트 단위로 검사한다.
     */
#define KW_GUARD_SITE_SPINOR    3u  /**<
     * \~english @brief drivers/flash/spinor_cb.c; bytes
     * \~korean  @brief drivers/flash/spinor_cb.c에서 바이트 단위로 검사한다.
     */
#define KW_GUARD_SITE_EMMC      4u  /**<
     * \~english @brief subsys/emmc; blocks
     * \~korean  @brief subsys/emmc에서 블록 단위로 검사한다.
     */
#define KW_GUARD_SITE_EMMC_CARD 5u  /**<
     * \~english @brief the card itself called an accepted address out of range; blocks
     * \~korean  @brief 검사를 통과한 주소를 카드 자체가 범위 밖으로 판정했다.
     *           블록 단위다.
     */
#define KW_GUARD_SITE_MMC_HOST  6u  /**<
     * \~english @brief drivers/mmc: the descriptors are not those of the request; bytes
     * \~korean  @brief drivers/mmc에서 디스크립터가 요청과 다르다.
     *           바이트 단위다.
     */
#define KW_GUARD_SITE_RAMDEV    7u  /**<
     * \~english @brief drivers/block/ramdev.c; bytes
     * \~korean  @brief drivers/block/ramdev.c에서 바이트 단위로 검사한다.
     */
#define KW_GUARD_SITE_RAMDISK   8u  /**<
     * \~english @brief drivers/block/ramdisk.c; bytes
     * \~korean  @brief drivers/block/ramdisk.c에서 바이트 단위로 검사한다.
     */
#define KW_GUARD_SITE_DMA       9u  /**<
     * \~english @brief a bus master and memory, or a register block that is closed to DMA; address, bytes
     * \~korean  @brief 버스 마스터와 메모리 간 전송 또는 DMA 접근이 금지된 레지스터 블록이다.
     *           주소와 바이트 수로 표시한다.
     */
#define KW_GUARD_SITE_PART      10u /**<
     * \~english @brief subsys/storage: a request that has left its partition, or its block of one, after it had been accepted;
     *           units of the device
     * \~korean  @brief subsys/storage에서 이미 허용된 요청이 파티션 또는 파티션 안의 해당 블록을 벗어났다.
     *           장치 단위다.
     */
#define KW_GUARD_SITE_SPI_CS    11u /**<
     * \~english @brief drivers/spi: the chip select of a flash, asked for by somebody who is not its driver; start: address of
     *           the struct kw_device of the bus, count: the chip select, or 0x102: probe() or resume(), 0x103: suspend()
     *           or remove() by somebody else than the driver core
     * \~korean  @brief drivers/spi에서 플래시 드라이버 외부가 플래시의 칩 선택을 요청했다.
     *           start는 버스의 struct kw_device 주소, count는 칩 선택 번호다. 드라이버 코어 이외의 코드가 probe()나 resume()을
     *           호출하면 0x102, suspend()나 remove()를 호출하면 0x103이다.
     */

#define KW_GUARD_SITE_MMC_CMD   12u /**<
     * \~english @brief drivers/mmc: a command that no eMMC of this system is sent, or whose range leaves the area that is
     *           selected; start: the opcode, count: the argument
     * \~korean  @brief drivers/mmc에서 이 시스템의 어떤 eMMC에도 보내지 않는 명령이거나 선택한 영역을 벗어나는 명령이다.
     *           start는 연산 코드, count는 인자다.
     */
#define KW_GUARD_SITE_MMC_PASS  13u /**<
     * \~english @brief drivers/mmc: an operation of a host controller, called past the eMMC subsystem; start: address of the
     *           struct kw_device of the host, count: the opcode, 0x100: bus conditions, 0x101: RST_n, 0x102: probe() or
     *           resume(), 0x103: suspend() or remove() by somebody else than the driver core
     * \~korean  @brief drivers/mmc에서 eMMC 서브시스템을 거치지 않고 호스트 컨트롤러 연산을 호출했다.
     *           start는 호스트의 struct kw_device 주소다. count는 연산 코드이며 버스 조건은 0x100, RST_n은 0x101이다. 드라이버
     *           코어 이외의 코드가 probe()나 resume()을 호출하면 0x102, suspend()나 remove()를 호출하면 0x103이다.
     */

#define KW_GUARD_SITE_DMA_PASS  14u /**<
     * \~english @brief drivers/dma: start() of a DMA controller, called past kw_dma_start(), or its stop() or left() for a
     *           channel that it does not have; start: address of the struct kw_device of the controller, count: the
     *           channel, 0x102: probe() or resume(), 0x103: suspend() or remove() by somebody else than the driver core
     * \~korean  @brief drivers/dma에서 kw_dma_start()를 거치지 않고 DMA 컨트롤러의 start()를 호출했거나 없는 채널에 stop() 또는
     *           left()를 호출했다.
     *           start는 컨트롤러의 struct kw_device 주소, count는 채널이다. 드라이버 코어 이외의 코드가 probe()나 resume()을
     *           호출하면 0x102, suspend()나 remove()를 호출하면 0x103이다.
     */

struct kw_guard_trip {              /**<
     * \~english @brief 16 bytes, one in the image
     * \~korean  @brief 16바이트이며 이미지에 하나만 있다.
     */
    uint32_t trips;                 /**<
         * \~english @brief since the start; stops at 0xFFFFFFFF
         * \~korean  @brief 시작 후 누적 횟수로 0xFFFFFFFF에서 멈춘다.
         */
    uint32_t start, count;          /**<
         * \~english @brief of the first trip, in the units of the site
         * \~korean  @brief 보호 기능이 처음 작동했을 때의 값이다.
         *           단위는 검사 지점에 따른다.
         */
    uint16_t site;                  /**<
         * \~english @brief of the first trip, KW_GUARD_SITE_*
         * \~korean  @brief 처음 작동한 검사 지점의 KW_GUARD_SITE_* 값이다.
         */
    uint8_t  latched;               /**<
         * \~english @brief 1: writes and erases of all storage are refused until the next reset
         * \~korean  @brief 1이면 다음 리셋까지 모든 저장 장치의 쓰기와 지우기를 거부한다.
         */
    uint8_t  reserved;
};

/**
 * \~english @brief An issue check has failed: records the first trip, counts all, latches, calls kw_guard_hook().
 *           Returns KW_EGUARD, for the caller to return. With KW_CFG_STORAGE_GUARD=1 it does nothing but that. Any context in
 *           which a driver runs.
 * \~korean  @brief 명령 직전 검사가 실패하면 첫 작동을 기록하고, 전체 횟수를 세고, 차단 상태를 유지하고, kw_guard_hook()을
 *           호출한다.
 *           호출자가 그대로 전달할 KW_EGUARD를 반환한다. KW_CFG_STORAGE_GUARD=1이면 이 반환만 한다. 드라이버가 실행되는 모든
 *           문맥에서 호출할 수 있다.
 */
int kw_guard_trip(uint32_t site, uint32_t start, uint32_t count);

/**
 * \~english @brief 1 if a storage read may put len bytes at buf: they do not reach around the end of the address space, and none
 *           of them lies in the load image of the running firmware (KW_CFG_STORAGE_GUARD_BUF): it runs from RAM, and
 *           nobody reads a medium into it on purpose.
 *           The entry check of every storage read. Any context.
 * \~korean  @brief 저장 장치를 읽어 buf에 len바이트를 넣어도 되면 1이다.
 *           주소 공간 끝을 넘어 처음으로 돌아가면 안 되고 한 바이트라도 실행 중인 펌웨어의 로드 이미지와 겹치면 안
 *           된다(KW_CFG_STORAGE_GUARD_BUF). 펌웨어는 RAM에서 실행하며 그 위에 매체 내용을 일부러 읽어 들일 일은 없다. 모든 저장
 *           장치 읽기의 진입 검사다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
#if KW_CFG_STORAGE_GUARD_BUF
int kw_guard_dest(const void *buf, uint32_t len);
#if KW_CFG_SIM_BUS
extern uintptr_t kw_guard_code[2];  /**<
     * \~english @brief host: a test says where the code lies, first and behind the last byte; 0, 0: nowhere
     * \~korean  @brief 호스트 테스트가 코드의 첫 주소와 마지막 바이트 바로 다음 주소를 지정한다.
     *           0, 0이면 해당 영역이 없다.
     */
#endif
#else
static inline int kw_guard_dest(const void *buf, uint32_t len) { return kw_span_mem(buf, len); }
#endif

/**
 * \~english @brief A copy of the record; all 0: no trip so far, or KW_CFG_STORAGE_GUARD=1.
 *           While a first trip is being recorded on another core its site may still read as 0. Any context.
 * \~korean  @brief 기록의 사본이다.
 *           모두 0이면 아직 작동한 적이 없거나 KW_CFG_STORAGE_GUARD=1이다. 다른 코어에서 처음 작동한 내용을 기록하는 동안에는
 *           검사 지점이 아직 0으로 읽힐 수 있다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
void kw_guard_get(struct kw_guard_trip *out);

/**
 * \~english @brief Called at every trip with the record, after it was written.
 *           Weak, does nothing: an application may define its own, to log or to stop the system with kw_fatal_hook(). Runs in the
 *           context of the request with the locks of its driver held: it calls no storage function.
 * \~korean  @brief 보호 기능이 작동할 때마다 기록을 쓴 뒤 그 기록을 인자로 호출한다.
 *           weak 기본 구현은 아무것도 하지 않는다. 앱에서 직접 정의해 로그를 남기거나 kw_fatal_hook()으로 시스템을 멈출 수 있다.
 *           요청을 처리하는 문맥에서 해당 드라이버의 잠금을 잡은 채 실행되므로 저장 장치 함수를 호출하지 않는다.
 */
void kw_guard_hook(const struct kw_guard_trip *t);

/**
 * \~english @brief 1 after a trip: the entry of every write and erase then returns KW_EGUARD.
 *           Always 0 without KW_CFG_STORAGE_GUARD_LATCH. Any context.
 * \~korean  @brief 보호 기능이 작동한 뒤에는 1이다.
 *           이후 모든 쓰기와 지우기는 진입 시 KW_EGUARD를 반환한다. KW_CFG_STORAGE_GUARD_LATCH가 없으면 항상 0이다. 어떤 실행
 *           문맥에서도 호출할 수 있다.
 */
#if KW_CFG_STORAGE_GUARD_LATCH
extern struct kw_guard_trip kw_guard_record;        /**<
     * \~english @brief private: kw_guard_get()
     * \~korean  @brief kw_guard_get() 내부용이다.
     */
static inline int kw_guard_latched(void) { return *(volatile const uint8_t *)&kw_guard_record.latched != 0u; }
#else
static inline int kw_guard_latched(void) { return 0; }
#endif

/* ---- areas that are closed for writing --------------------------------------------------------------------------------------
 *
 * Closed from the start, on every medium and whichever call of its driver, of the partitions or above them wants to write, erase,
 * trim or discard. There is no way around the driver on the bus below it: kw_spi_mem() and kw_spi_transfer() refuse the chip select
 * of a flash (kw/drivers/spi.h), and an eMMC takes no command from anybody but its subsystem (kw/drivers/mmc.h).
 *
 *   KW_GUARD_ID_<LABEL>         a boot slot (partition with kw,index 1 to 4), a partition with kw,guarded, and one with read-only,
 *                               which cannot be opened
 *   KW_GUARD_ID_<HOST>_BOOT1    a boot area of an eMMC as a whole, with or without partitions; _BOOT2 the other one. To write a
 *                               partition inside it, open that partition; the open area alone does not open its partitions
 *
 * The slots that the system runs from (KW_CFG_BOOT, information block) stay closed when they are open, but for their state
 * block, where the updater confirms them. Everything else on a device, with or without a partition, is not concerned.
 *
 *     if (kw_guard_open(KW_GUARD_ID_FACTORY, KW_GUARD_KEY(KW_GUARD_ID_FACTORY)) == KW_OK) {
 *         r = kw_part_write(&kw_partitions[KW_PART_FACTORY], 0, data, len);
 *         kw_guard_close(KW_GUARD_ID_FACTORY);
 *     }
 *
 * An open area is open for every thread. The key is no secret: it makes the opening a line of code that a reader finds. The
 * updater opens the slot under work by itself, for the time of each of its calls.
 * 쓰기가 잠긴 영역이다. 처음부터 모든 매체에서 잠겨 있으며 드라이버, 파티션, 상위 계층 중 어디에서 쓰기, 지우기, trim,
 * discard를 요청해도 적용된다. 하위 버스를 통해 드라이버를 우회할 수도 없다. kw_spi_mem()과 kw_spi_transfer()는 플래시의 칩
 * 선택을 거부하며(kw/drivers/spi.h) eMMC는 해당 서브시스템이 보낸 명령만 받는다(kw/drivers/mmc.h). KW_GUARD_ID_<LABEL>은 부팅
 * slot(kw,index가 1~4인 파티션), kw,guarded가 붙은 파티션, 열 수 없는 read-only 파티션을 가리킨다. KW_GUARD_ID_<HOST>_BOOT1은
 * 파티션 유무와 관계없이 eMMC의 부팅 영역 하나 전체를 가리키며 _BOOT2는 다른 쪽이다. 내부 파티션에 쓰려면 그 파티션을 열어야
 * 한다. 영역을 열어도 안의 파티션까지 열리지는 않는다. 시스템이 실행 중인 slot(KW_CFG_BOOT, 정보 블록)은 열더라도 업데이터가
 * 확정에 쓰는 상태 블록 외에는 잠겨 있다. 장치의 나머지 영역은 파티션 유무와 관계없이 영향을 받지 않는다. 사용 예는 if
 * (kw_guard_open(KW_GUARD_ID_FACTORY, KW_GUARD_KEY(KW_GUARD_ID_FACTORY)) == KW_OK) { r =
 * kw_part_write(&kw_partitions[KW_PART_FACTORY], 0, data, len); kw_guard_close(KW_GUARD_ID_FACTORY); } 이다. 열린 영역은 모든
 * 스레드에 열린다. 키는 비밀값이 아니며 코드를 읽을 때 영역을 여는 줄이 눈에 띄게 한다. 업데이터는 호출할 때마다 작업하는
 * 동안만 해당 slot을 직접 연다. */
#define KW_GUARD_KEY(id) (0x4B570000u ^ (uint32_t)(id) * 0x9E37u)

struct kw_device;
#if KW_CFG_DRIVER_MODEL && !defined(KW_MODULE_BUILD)
/**
 * \~english @brief For drivers of storage devices, behind the entry check of every write, erase, trim and discard.
 *           area: 0, or the boot area of an eMMC; start, count: units of the device. KW_OK, also for count 0; KW_EPERM: the range
 *           meets an area that is closed. Any context.
 * \~korean  @brief 저장 장치 드라이버에서 쓰기, 지우기, trim, discard의 진입 검사 뒤에 호출한다.
 *           area는 0 또는 eMMC 부팅 영역이며 start와 count는 장치 단위다. count가 0인 경우에도 KW_OK다. 범위가 잠긴 영역과 겹치면
 *           KW_EPERM이다. 어떤 실행 문맥에서도 호출할 수 있다.
 */
int kw_guard_write(const struct kw_device *dev, uint32_t area, uint32_t start, uint32_t count);
/**
 * \~english @brief Opens area `id` for writing until kw_guard_close().
 *           KW_OK, also if it is open; KW_EINVAL: no such area, or key is not KW_GUARD_KEY(id); KW_EPERM: a read-only partition.
 *           Any context.
 * \~korean  @brief kw_guard_close()까지 영역 `id`에 쓰기를 허용한다.
 *           이미 열려 있어도 KW_OK다. 영역이 없거나 키가 KW_GUARD_KEY(id)와 다르면 KW_EINVAL, 읽기 전용 파티션이면 KW_EPERM이다.
 *           어떤 실행 문맥에서도 호출할 수 있다.
 */
int kw_guard_open(uint32_t id, uint32_t key);
/**
 * \~english @brief Without effect on an area that is closed, or that does not exist.
 *           Any context.
 * \~korean  @brief 이미 닫혀 있거나 없는 영역에는 아무 효과가 없다.
 *           어떤 실행 문맥에서도 호출할 수 있다.
 */
void kw_guard_close(uint32_t id);
#else   /* a device whose driver is a loadable module has no partitions, and an image without the driver model no table
         * 드라이버가 동적 로드 모듈인 장치에는 파티션이 없고 드라이버 모델이 없는 이미지에는 테이블이 없다. */
static inline int kw_guard_write(const struct kw_device *dev, uint32_t area, uint32_t start, uint32_t count)
{
    (void)dev; (void)area; (void)start; (void)count;
    return KW_OK;
}
#endif
#if KW_CFG_SIM_BUS
extern uint32_t kw_guard_all_open;      /**<
     * \~english @brief host: 1: nothing is closed, for a test that is about something else
     * \~korean  @brief 호스트에서 1이면 다른 기능을 시험할 수 있도록 모든 영역을 연다.
     */
#endif

/* ---- for storage code: a check that belongs to a layer ----------------------------------------------------------------
 *
 *     if (!KW_GUARD_CHECK(RAMDISK_L2, kw_span_ok(off, size, block_size)))
 *         return KW_EINVAL;
 *
 * In a firmware this is the condition and nothing else. On the host it also counts the refusals of the layer, and a test build
 * can take out one layer (KW_GUARD_MUT) to show that another one still stops the request and that a test notices the loss.
 * A package that adds a layer adds its name here, in front of KW_GUARD_LAYERS.
 * 저장 코드에서 특정 계층의 검사를 표시한다. 예를 들어 if (!KW_GUARD_CHECK(RAMDISK_L2, kw_span_ok(off, size, block_size)))
 * return KW_EINVAL; 처럼 쓴다. 펌웨어에는 조건식만 남는다. 호스트에서는 계층별 거부 횟수도 센다. 테스트 빌드에서는 계층 하나를
 * 제거해(KW_GUARD_MUT) 다른 계층이 여전히 요청을 막고 테스트가 누락을 감지하는지 확인할 수 있다. 새 계층을 추가하는 패키지는
 * 여기 KW_GUARD_LAYERS 앞에 이름을 추가한다. */
#if KW_CFG_SIM_BUS
enum kw_guard_layer {
    KW_GUARD_LATCH,                                                     /**<
         * \~english @brief the refusal of writes after a trip
         * \~korean  @brief 보호 기능 작동 후 쓰기 거부
         */
    KW_GUARD_SEAL,                                                      /**<
         * \~english @brief kw_seal_ok() of every issue check
         * \~korean  @brief 각 명령 직전 검사의 kw_seal_ok()
         */
    KW_GUARD_SPINOR_L1, KW_GUARD_SPINOR_L2, KW_GUARD_SPINOR_L4,         /**<
         * \~english @brief spinor_cb.c
         * \~korean  @brief spinor_cb.c의 검사
         */
    KW_GUARD_RAMDISK_L1, KW_GUARD_RAMDISK_L2, KW_GUARD_RAMDISK_L4,      /**<
         * \~english @brief ramdisk.c
         * \~korean  @brief ramdisk.c의 검사
         */
    KW_GUARD_FS_L1, KW_GUARD_FS_L3,                                     /**<
         * \~english @brief kw_fs.c: superblock, block device below littlefs
         * \~korean  @brief kw_fs.c의 슈퍼블록과 littlefs 아래 블록 장치
         */
    KW_GUARD_NOR_L1, KW_GUARD_NOR_L2, KW_GUARD_NOR_L4,                  /**<
         * \~english @brief spi_nor.c
         * \~korean  @brief spi_nor.c의 검사
         */
    KW_GUARD_NOR_SEC,                                                   /**<
         * \~english @brief spi_nor.c: a security register that nobody has opened
         * \~korean  @brief spi_nor.c에서 아직 열지 않은 보안 레지스터
         */
    KW_GUARD_EMMC_L1, KW_GUARD_EMMC_READ2,                              /**<
         * \~english @brief subsys/emmc: SEC_COUNT against CSD, EXT_CSD read twice
         * \~korean  @brief subsys/emmc에서 SEC_COUNT를 CSD와 대조하고 EXT_CSD를 두 번 읽는다.
         */
    KW_GUARD_EMMC_BUF, KW_GUARD_EMMC_L2, KW_GUARD_EMMC_L4,              /**<
         * \~english @brief buffer, entry, issue
         * \~korean  @brief 버퍼, 진입, 명령 직전 검사
         */
    KW_GUARD_EMMC_MODE,                                                 /**<
         * \~english @brief sector or byte addresses, stored twice
         * \~korean  @brief 섹터 주소 또는 바이트 주소를 두 번 저장한다.
         */
    KW_GUARD_EMMC_CARD,                                                 /**<
         * \~english @brief the device refuses an address that both have accepted
         * \~korean  @brief 두 검사에서 허용한 주소를 장치가 거부한다.
         */
    KW_GUARD_MEM_M1,                                                    /**<
         * \~english @brief kw_guard_dest() at the entry of a storage read
         * \~korean  @brief 저장 장치 읽기 진입 시 kw_guard_dest() 검사
         */
    KW_GUARD_DMA_M2,                                                    /**<
         * \~english @brief kw_dma_map(), here that of arch/sim
         * \~korean  @brief kw_dma_map() 검사로 여기서는 arch/sim 구현을 쓴다.
         */
    KW_GUARD_DMA_M3, KW_GUARD_SPI_DMA_M3, KW_GUARD_MMC_M3,              /**<
         * \~english @brief dma_core.c, spi_dma.c, the hosts of drivers/mmc
         * \~korean  @brief dma_core.c, spi_dma.c, drivers/mmc의 호스트
         */
    KW_GUARD_POLICY,                                                    /**<
         * \~english @brief kw_guard_write(): an area that nobody has opened
         * \~korean  @brief kw_guard_write()에서 아직 열지 않은 영역을 검사한다.
         */
    KW_GUARD_RAMDEV_L2, KW_GUARD_RAMDEV_L4,                             /**<
         * \~english @brief ramdev.c
         * \~korean  @brief ramdev.c의 검사
         */
    KW_GUARD_PART_L1, KW_GUARD_PART_L3, KW_GUARD_PART_L4,               /**<
         * \~english @brief kw_storage.c: at attach, window, the sum behind it
         * \~korean  @brief kw_storage.c에서 연결 시점, 허용 범위, 그 뒤의 합계를 검사한다.
         */
    KW_GUARD_PB_L3, KW_GUARD_PB_L4,                                     /**<
         * \~english @brief its block devices: bytes of a block, units of a block
         * \~korean  @brief 해당 블록 장치에서 블록당 바이트 수와 장치 단위 수를 검사한다.
         */
    KW_GUARD_UPDATE_L3, KW_GUARD_UPDATE_PIECE,                          /**<
         * \~english @brief kw_update.c: bytes of a slot, piece of an image file
         * \~korean  @brief kw_update.c에서 slot의 바이트 수와 이미지 파일 조각을 검사한다.
         */
    KW_GUARD_SPI_ENTRY, KW_GUARD_SPI_ISSUE,                             /**<
         * \~english @brief chip select of a flash: spi_core.c, the controller drivers
         * \~korean  @brief spi_core.c와 컨트롤러 드라이버에서 플래시의 칩 선택을 검사한다.
         */
    KW_GUARD_SPI_HELD,                                                  /**<
         * \~english @brief controller drivers: the caller holds the bus of a flash
         * \~korean  @brief 컨트롤러 드라이버에서 호출자가 플래시 버스를 점유했는지 확인한다.
         */
    KW_GUARD_SPI_LIFE,                                                  /**<
         * \~english @brief and it is the driver core that starts or stops them, or the flash
         * \~korean  @brief 컨트롤러 드라이버나 플래시를 시작하거나 중지하는 주체가 드라이버 코어인지도 확인한다.
         */
    KW_GUARD_SPI_OWNER,                                                 /**<
         * \~english @brief spi_core.c: the line that the driver of the flash asks for
         * \~korean  @brief spi_core.c에서 플래시 드라이버가 요청한 라인을 검사한다.
         */
    KW_GUARD_MMC_OWNER, KW_GUARD_MMC_CMD, KW_GUARD_MMC_WIRE,            /**<
         * \~english @brief mmc_core.c: who sends a command, which, and where to
         * \~korean  @brief mmc_core.c에서 누가 어떤 명령을 어디로 보내는지 검사한다.
         */
    KW_GUARD_MMC_PASS,                                                  /**<
         * \~english @brief the hosts of drivers/mmc: it has come through mmc_core.c
         * \~korean  @brief drivers/mmc의 호스트에서 mmc_core.c를 거쳤는지 확인한다.
         */
    KW_GUARD_MMC_LIFE,                                                  /**<
         * \~english @brief and it is the driver core that starts or stops them
         * \~korean  @brief 시작하거나 중지하는 주체가 드라이버 코어인지도 확인한다.
         */
    KW_GUARD_DMA_ENTRY, KW_GUARD_DMA_OWNER,                             /**<
         * \~english @brief dma_core.c: a closed register block, and its one exception
         * \~korean  @brief dma_core.c에서 접근이 잠긴 레지스터 블록과 그 유일한 예외를 검사한다.
         */
    KW_GUARD_DMA_PASS, KW_GUARD_DMA_ISSUE,                              /**<
         * \~english @brief the drivers of drivers/dma: who starts, and which addresses
         * \~korean  @brief drivers/dma의 드라이버에서 누가 시작하는지, 어느 주소를 쓰는지 검사한다.
         */
    KW_GUARD_DMA_LIFE,                                                  /**<
         * \~english @brief and it is the driver core that starts or stops them
         * \~korean  @brief 시작하거나 중지하는 주체가 드라이버 코어인지도 확인한다.
         */
    KW_GUARD_LAYERS
};
#define KW_GUARD_BIT(layer) (1ull << KW_GUARD_##layer)
#ifndef KW_GUARD_MUT                                /**
 * \~english @brief the layers that are missing, KW_GUARD_BIT() of each
 * \~korean  @brief 제외된 계층을 각 계층의 KW_GUARD_BIT()로 나타낸다.
 */
#define KW_GUARD_MUT 0ull
#endif
extern uint32_t kw_guard_seen[KW_GUARD_LAYERS];     /**<
     * \~english @brief refusals by layer since the start; a test may clear them
     * \~korean  @brief 시작 후 계층별 거부 횟수다.
     *           테스트에서 초기화할 수 있다.
     */
void kw_guard_refusal(enum kw_guard_layer layer);
static inline int kw_guard_check(enum kw_guard_layer layer, int ok)
{
    if (ok || ((KW_GUARD_MUT) >> layer & 1u) != 0u)
        return 1;
    kw_guard_refusal(layer);
    return 0;
}
#define KW_GUARD_CHECK(layer, ok) kw_guard_check(KW_GUARD_##layer, (ok))
#else
#ifdef KW_GUARD_MUT
#error "KW_GUARD_MUT takes a storage guard out: it is for host tests only"
#endif
#define KW_GUARD_CHECK(layer, ok) (ok)
#endif

#ifdef __cplusplus
}
#endif

#endif /* KW_GUARD_H / KW_GUARD_H 헤더 가드 끝. */
