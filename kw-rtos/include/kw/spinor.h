/**
 * @file
 * \~english @brief kw-rtos: SPI NOR flash behind two functions of the application, for firmware without a devicetree node for its
 *           flash (or without the driver model at all): a block device for kw_fs_mount().
 *
 *           One line, 3 address bytes, 4 KiB sectors. A board that describes its flash in the devicetree uses the device instead
 *           (kw/drivers/flash.h), which knows protection, four lines and the security registers.
 *
 *           Every request is checked against the size of the chip, twice (kw/guard.h). What is NOT here: this driver knows no
 *           partitions, so nothing keeps its user from writing over a boot slot or another part of the chip that holds something
 *           else.
 *
 *           The two functions may use an SPI bus of class "spi" only for a chip that no devicetree node describes: the bus API
 *           refuses the chip select of a flash node (kw/drivers/spi.h). To protect such a chip, describe it and use the device.
 * \~korean  @brief kw-rtos에서 플래시의 devicetree 노드가 없거나 드라이버 모델이 없는 펌웨어용 SPI NOR 플래시다.
 *           애플리케이션 함수 두 개로 kw_fs_mount()용 블록 장치를 제공한다. 신호선 하나, 주소 3바이트, 섹터 4 KiB를 쓴다.
 *           devicetree에 플래시를 기술한 보드는 보호 기능, 신호선 네 개, 보안 레지스터를 지원하는 장치(kw/drivers/flash.h)를
 *           쓴다. 모든 요청은 칩 크기와 두 번 대조한다(kw/guard.h). 이 드라이버는 파티션을 모르므로 사용자가 부팅 slot이나 다른
 *           데이터가 든 영역을 덮어써도 막을 수 없다. 두 함수는 devicetree에 해당 칩 노드가 없을 때만 "spi" 클래스 버스를 쓸 수
 *           있다. 버스 API가 플래시 노드의 칩 선택을 거부하기 때문이다(kw/drivers/spi.h). 칩을 보호하려면 devicetree에 기술하고
 *           장치를 쓴다.
 */
#ifndef KW_SPINOR_H
#define KW_SPINOR_H

#include <stdint.h>
#include <kw/blockdev.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * \~english @brief One chip.
 *           The application sets the first four members; the object must stay valid while its block device is in use.
 * \~korean  @brief 칩 하나다.
 *           애플리케이션이 처음 네 멤버를 설정하며 블록 장치를 쓰는 동안 객체가 유효해야 한다.
 */
typedef struct kw_spinor {
    /**
     * \~english @brief Drives the chip select: on = 1 asserts it (low), 0 releases it.
     * \~korean  @brief 칩 선택을 제어한다.
     *           on = 1이면 활성화(low)하고 0이면 해제한다.
     */
    void (*select)(void *ctx, int on);
    /**
     * \~english @brief Clocks `len` bytes.
     *           tx == NULL sends 0xFF; rx == NULL discards.
     * \~korean  @brief 클록으로 `len`바이트를 전송한다.
     *           tx == NULL이면 0xFF를 보내고 rx == NULL이면 수신값을 버린다.
     */
    void (*xfer)(void *ctx, const uint8_t *tx, uint8_t *rx, uint32_t len);
    /**
     * \~english @brief Called between two looks at the status while the chip is busy (an erase takes about 50 ms, a page program
     *           1 ms).
     *           It may return at once or sleep: nobody knows how long it takes, so the wait ends after 4,000,000 looks. NULL: the
     *           driver sleeps itself, and the wait ends after 100 ms (program) or 3000 ms (erase).
     * \~korean  @brief 칩이 작업 중일 때 상태를 확인하는 사이에 호출한다(지우기는 약 50 ms, 페이지 프로그램은 1 ms).
     *           즉시 돌아오거나 잠들 수 있어 걸리는 시간을 모르므로 4,000,000번 확인한 뒤 대기를 끝낸다. NULL이면 드라이버가 직접
     *           잠들며 프로그램은 100 ms, 지우기는 3000 ms 후 대기를 끝낸다.
     */
    void (*wait)(void *ctx);
    void *ctx;                  /**<
         * \~english @brief first argument of the three
         * \~korean  @brief 세 함수의 첫 번째 인자
         */
    uint32_t size;              /**<
         * \~english @brief bytes; filled in by kw_spinor_init()
         * \~korean  @brief 바이트 수로 kw_spinor_init()이 채운다.
         */
    uint8_t id[3];              /**<
         * \~english @brief JEDEC ID: maker, type, capacity
         * \~korean  @brief JEDEC ID는 제조사, 종류, 용량 순이다.
         */
    uint8_t state;              /**<
         * \~english @brief private
         * \~korean  @brief 내부용
         */
    struct kw_seal top;         /**<
         * \~english @brief private: size, for the last check before an address is sent
         * \~korean  @brief 내부용 크기다.
         *           주소를 보내기 직전의 마지막 검사에 쓴다.
         */
    kw_blockdev_t dev;          /**<
         * \~english @brief pass &dev to kw_fs_mount()
         * \~korean  @brief kw_fs_mount()에 &dev를 넘긴다.
         */
} kw_spinor_t;

/**
 * \~english @brief Detects the chip and fills in nor->dev: 4 KiB blocks, read and program size 1.
 *           Set select, xfer, wait and ctx first.
 *           size_bytes   size of the chip, a multiple of 4 KiB from 16 KiB to 16 MiB; 0: take it from the JEDEC ID. Less than the
 *                        ID tells: the rest of the chip is out of reach KW_OK; KW_EIO: no flash answers or it stays busy;
 *                        KW_EINVAL: select or xfer is NULL, the size is out of range, more than the ID tells or, with 0, not told
 *                        by the chip. The functions of nor->dev return 0 or a negative KW_* code; KW_EINVAL: a block or a piece
 *                        outside the chip or its block, buf NULL; KW_EGUARD: see kw/guard.h; after a program or erase that timed
 *                        out they return KW_ETIMEOUT as long as the chip is still at work. Thread, or before the scheduler
 *                        starts.
 * \~korean  @brief 칩을 감지하고 nor->dev를 채운다.
 *           블록은 4 KiB, 읽기와 프로그램 크기는 1이다. select, xfer, wait, ctx부터 설정한다. size_bytes는 칩 크기로 16 KiB~16
 *           MiB 범위의 4 KiB 배수다. 0이면 JEDEC ID에서 읽고 ID의 크기보다 작게 지정하면 나머지 영역에는 접근할 수 없다. 성공하면
 *           KW_OK다. 플래시가 응답하지 않거나 계속 busy면 KW_EIO다. select나 xfer가 NULL이거나 크기가 범위를 벗어나거나 ID보다
 *           크거나 0을 지정했는데 칩이 크기를 알려주지 않으면 KW_EINVAL이다. nor->dev 함수들은 0 또는 음수 KW_* 코드를 반환한다.
 *           블록이나 조각이 칩 또는 해당 블록 밖이거나 buf가 NULL이면 KW_EINVAL이다. KW_EGUARD는 kw/guard.h를 참조한다.
 *           프로그램이나 지우기에서 시간이 초과되면 칩이 계속 작업하는 동안 KW_ETIMEOUT을 반환한다. 스레드에서 또는 스케줄러 시작
 *           전에 쓴다.
 */
int kw_spinor_init(kw_spinor_t *nor, uint32_t size_bytes);

#ifdef __cplusplus
}
#endif
#endif /* KW_SPINOR_H / KW_SPINOR_H 끝 */
