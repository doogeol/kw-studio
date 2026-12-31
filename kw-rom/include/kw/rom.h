/**
 * @file
 * \~english @brief Core 0 boot policy, image checks and hand-off.
 * \~korean  @brief 0번 코어에서 수행하는 부팅 정책, 이미지 검사와 제어권 전달을 담당한다.
 */
#ifndef KW_ROM_H
#define KW_ROM_H
#include <kw/driver.h>
#include <kw/boot_share.h>
#include <kw/block.h>
#include <kw/storage.h>
#include <kw/stream.h>
#include <kw/arch.h>

#ifdef KW_HOST_TEST
void     host_fail_signal(void);        /**<
     * \~english @brief counts the rounds of rom_main(); leaves it by longjmp at the test's limit
     * \~korean  @brief rom_main()의 라운드 수를 세고 테스트 한도에 이르면 longjmp로 빠져나간다.
     */
#undef  board_fail_signal
#define board_fail_signal() host_fail_signal()
#endif

/**
 * \~english @brief Hooks of SoC and board.
 *           kw_soc.h or kw_board.h names the ones it implements by a macro of the same name; the rest get these defaults, so a
 *           build can never contain a hook that is silently not called. What a hook must do:
 *             void soc_early_init(void)      first C call on core 0: clock gates and pins of the ROM's own devices; the reset
 *                                            clock stays
 *             uint32_t soc_reset_reason(void)  code of contract 5.2, 0 = unknown
 *             void soc_emmc_clock_on(void)   clock and block reset of the eMMC host; DW MSHC: also the drive-clock phase, which
 *                                            must not be zero because the driver uses the hold register
 *             void soc_emmc_glue(void)       DWC_mshc: vendor area (card type, pads) and card detect: where the SoC does not tie
 *                                            that input, Host Control 1 (0x28) = 0xC0 forces "card present"
 *             int soc_stream_allowed(void)   0 = the recovery stream was removed for ever (OTP)
 *             uint32_t rom_floor(uint32_t type)  lowest rollback level accepted for an image type (contract 4.6)
 *             int rom_sig_check(const struct kw_img_hdr *h, const uint8_t *payload, const uint8_t *sig)
 *                                            0 = accept. h = the header as it was checked; sizes are h->payload_size and
 *                                            h->sig_size; sig_size 0 = no block, the hook decides
 *             int board_strap_recovery(void) 1 = a strap asks for the stream instead of storage; read in every round
 *             void board_fail_signal(void)   nothing could be started, or an exception in the ROM: LED, pin
 *             void board_boot_policy(uint32_t medium)
 *                                            optional search for this open medium (kw/boot_policy.h)
 *             uint32_t board_media(void)     order of the storage media, first in bits 7:0, 0 ends; for a board with a strap, the
 *             others
 *                                            say it in the devicetree
 *             uint32_t board_id(void)        board id for the identity check, 0 = unknown: any board passes
 * \~korean  @brief SoC와 보드의 훅이다.
 *           kw_soc.h 또는 kw_board.h에서 구현한 훅은 같은 이름의 매크로로 지정하고 나머지는 여기의 기본값을 쓴다. 따라서 빌드에
 *           포함된 훅이 모르는 사이 호출에서 빠지는 일이 없다. void soc_early_init(void)는 코어 0의 첫 C 호출로 ROM 장치의 클록
 *           게이트와 핀을 설정하고 리셋 클록을 유지한다. uint32_t soc_reset_reason(void)는 계약 5.2의 코드로 0은 미상이다. void
 *           soc_emmc_clock_on(void)는 eMMC 호스트의 클록과 블록 리셋을 처리한다. DW MSHC에서는 드라이버가 홀드 레지스터를 쓰므로
 *           구동 클록 위상도 0이 아닌 값으로 설정한다. void soc_emmc_glue(void)는 DWC_mshc의 벤더 영역(카드 종류, 패드)과 카드
 *           감지를 설정한다. SoC가 입력을 고정하지 않으면 Host Control 1(0x28) = 0xC0으로 카드가 있다고 강제한다. int
 *           soc_stream_allowed(void)가 0이면 복구 스트림을 영구 제거한 상태다(OTP). uint32_t rom_floor(uint32_t type)은 해당
 *           이미지 종류의 최저 허용 롤백 수준이다(계약 4.6). int rom_sig_check(const struct kw_img_hdr *h, const uint8_t
 *           *payload, const uint8_t *sig)는 0이면 허용한다. h는 검사한 그대로의 헤더이고 크기는 h->payload_size와 h->sig_size다.
 *           sig_size가 0이면 블록이 없으며 훅이 결정한다. int board_strap_recovery(void)는 매 라운드에 읽으며 1이면 스트랩이 저장
 *           장치 대신 스트림을 요청한다. void board_fail_signal(void)는 시작할 이미지가 없거나 ROM에 예외가 나면 LED나 핀으로
 *           알린다. uint32_t board_media(void)는 스트랩이 있는 보드의 저장 매체 순서다. 첫 매체는 비트 7:0이고 0에서 끝난다. 다른
 *           보드는 devicetree에 지정한다. uint32_t board_id(void)는 식별 검사용 보드 ID다. 0은 미상이며 모든 보드가 통과한다.
 */
#ifndef soc_early_init
#define soc_early_init()       ((void)0)
#endif
#ifndef soc_reset_reason
#define soc_reset_reason()     0u
#endif
#ifndef soc_stream_allowed
#define soc_stream_allowed()   1
#endif
#ifndef board_media
#define board_media()          KW_DT_BOOT_MEDIA
#endif
#ifndef board_id
#define board_id()             KW_DT_BOARD_ID
#endif
#ifndef board_strap_recovery
#define board_strap_recovery() 0
#endif
#ifndef board_fail_signal
#define board_fail_signal()    ((void)0)
#endif
#ifdef rom_floor
#define KW_ROM_HAS_FLOOR 1
#else
#define KW_ROM_HAS_FLOOR 0
#endif
#ifdef rom_sig_check
#define KW_ROM_HAS_SIG 1
#else
#define KW_ROM_HAS_SIG 0
#define rom_sig_check(h, payload, sig) 0
#endif

/**
 * \~english @brief Everything below runs on core 0 only, in Thread mode with interrupts masked, on the ROM's own stack.
 *           No image may call it: the ROM offers no services. Results: 0 = done, -1 = failed, unless stated.
 * \~korean  @brief 이 아래는 코어 0에서만 인터럽트를 마스킹한 채 Thread 모드로 ROM 자체 스택을 써서 실행한다.
 *           ROM은 서비스를 제공하지 않으므로 어떤 이미지도 호출하면 안 된다. 따로 명시하지 않으면 0은 완료, -1은 실패다.
 */

/**
 * \~english @brief CRC-32 (IEEE 802.3, as zlib) of len bytes at p; len may be 0.
 *           Serves the watchdog every 4 KiB.
 * \~korean  @brief p부터 len바이트의 CRC-32(IEEE 802.3, zlib과 같음)를 구한다.
 *           len은 0이어도 된다. 4 KiB마다 watchdog을 갱신한다.
 */
uint32_t kw_crc32(const void *p, uint32_t len);
#ifdef KW_HOST_TEST
#include <string.h>                     /* the build machine's own memcpy / 빌드 머신 자체의 memcpy */
#else
void *memcpy(void *dst, const void *src, size_t n);     /**<
     * \~english @brief the compiler may call it too
     * \~korean  @brief 컴파일러도 호출할 수 있다.
     */
#endif
/**
 * \~english @brief Examines nslots (1 or 2) slots from slot0 for an image of `type` (KW_IMG_TYPE_*; 0 = either, stream only),
 *           orders them as contract 4.1 says (`want` = slot named by the request, 0 = none), loads and starts the first of
 *           rank >= minrank that passes (2 = requested and confirmed images only, 1 = all).
 *           Writes the reject codes of slots 1..4 into the information block. Returns only when nothing was started: the reject
 *           code of the candidate handled last.
 * \~korean  @brief slot0부터 nslots개(1 또는 2)의 slot에서 `type`에 맞는 이미지(KW_IMG_TYPE_*, 0이면 두 종류 모두 허용하되
 *           스트림에서만 사용)를 찾는다.
 *           계약 4.1에 따라 정렬한다(`want`는 요청한 slot, 0이면 없음). rank >= minrank인 이미지 중 처음 통과한 것을 로드해
 *           시작한다(2는 요청한 이미지와 확정한 이미지만, 1은 모두). 정보 블록에 slot 1..4의 거부 코드를 기록한다. 아무것도
 *           시작하지 못했을 때만 마지막으로 처리한 후보의 거부 코드를 반환한다.
 */
uint32_t rom_boot_pair(uint32_t type, uint32_t slot0, uint32_t nslots, uint32_t want, uint32_t minrank);
/**
 * \~english @brief Leaves the ROM for ever: barriers, MSP = word 0 and pc = word 1 of the table at `table`, r0 = shared block, r1
 *           = 0x4342574B.
 *           Host tests: the harness records the jump and leaves by longjmp.
 * \~korean  @brief ROM을 떠나 다시 돌아오지 않는다.
 *           배리어를 실행하고 `table`의 워드 0을 MSP에, 워드 1을 pc에 넣는다. r0은 공유 블록이고 r1은 0x4342574B다. 호스트
 *           테스트에서는 하네스가 점프를 기록하고 longjmp로 빠져나간다.
 */
void rom_jump(uint32_t table) __attribute__((noreturn));
void rom_main(void) __attribute__((noreturn));      /**<
     * \~english @brief called by the reset code on core 0, bss cleared
     * \~korean  @brief 코어 0의 리셋 코드가 bss를 비운 뒤 호출한다.
     */
void rom_fault(void) __attribute__((noreturn));     /**<
     * \~english @brief every exception inside the ROM: signal, reset request
     * \~korean  @brief ROM에서 예외가 나면 항상 신호를 보내고 리셋을 요청한다.
     */
extern uint32_t rom_req;                /**<
     * \~english @brief bits 15:0 of the request of this start (contract 5.3), 0 = none
     * \~korean  @brief 이번 시작 요청의 비트 15:0(계약 5.3)이다.
     *           0이면 요청이 없다.
     */
#endif
