/**
 * @file
 * \~english @brief BL1 boot policy. The ROM loads BL1 into the end of code RAM. BL1 picks a firmware image,
 *           loads it below itself and jumps to it. Section numbers refer to doc/boot-contract.md, version 1.0.
 * \~korean  @brief BL1 부팅 정책이다. ROM이 BL1을 코드 RAM 끝에 올리면 BL1이 펌웨어를 골라 자신보다 낮은
 *           주소에 올리고 그곳으로 점프한다. 절 번호는 doc/boot-contract.md의 부팅 계약 1.0을 가리킨다.
 */
#ifndef KW_BL1_H
#define KW_BL1_H
#include <kw/driver.h>
#include <kw/block.h>
#include <kw/storage.h>
#include <kw/stream.h>
#include <kw/boot_share.h>              /* numbers and structures of the contract / 계약에서 정한 숫자와 구조체 */
#include <kw/layout.h>                  /* KW_BL1_BASE / KW_BL1_BASE 정의 */
#include <kw/arch.h>                    /* kw_arch_reset() / kw_arch_reset() 선언 */

#define SHARE bl1_share

/**
 * \~english @brief Hooks of chip and board.
 *           kw_soc.h or kw_board.h names the ones it implements by a macro of the same name; the rest get these defaults. A hook
 *           that is not named here does not exist.
 * \~korean  @brief 칩과 보드의 훅이다.
 *           kw_soc.h 또는 kw_board.h에서 구현한 훅은 같은 이름의 매크로로 지정하고 나머지는 이 기본값을 쓴다. 여기에 없는 훅은
 *           없다.
 */
/* A chip or board can forbid recovery I/O before any UART access. */
#ifndef soc_stream_allowed
#define soc_stream_allowed()  1
#endif
/**
 * \~english @brief soc_fixups(rom): first call of bl1_main(): every work-around whose range of ROM versions holds rom (0 =
 *           unknown).
 * \~korean  @brief soc_fixups(rom)은 bl1_main()이 처음 호출한다.
 *           rom이 적용 대상 ROM 버전 범위에 드는 우회 조치를 모두 수행한다(0은 버전 미상).
 */
#ifndef soc_fixups
#define soc_fixups(rom)       ((void)(rom))
#endif
/**
 * \~english @brief board_id(): board id for the identity check of a firmware; 0 = every board.
 *           A board that reads it from a strap names it.
 * \~korean  @brief board_id()는 펌웨어 식별 검사에 쓸 보드 ID를 반환한다.
 *           0은 모든 보드에 해당한다. 스트랩에서 ID를 읽는 보드는 이 훅을 지정한다.
 */
#ifndef board_id
#define board_id()             KW_DT_BOARD_ID
#endif
/**
 * \~english @brief board_medium(): the storage medium (1, 2 or 3, one that this build has) that is searched first when the
 *           information block names none.
 *           A build with eMMC and NOR searches the other one after it.
 * \~korean  @brief board_medium()은 정보 블록에 매체가 없을 때 먼저 찾을 저장 매체다(1, 2, 3 중 이 빌드가 지원하는 값).
 *           eMMC와 NOR를 모두 넣은 빌드는 그다음에 다른 매체도 찾는다.
 */
#ifndef board_medium
#define board_medium()         (KW_DT_BOOT_MEDIA & 0xFFu)
#endif
/**
 * \~english @brief board_fail_signal(): nothing could be started, or an exception: a LED, a pin.
 * \~korean  @brief 시작할 이미지가 없거나 예외가 나면 board_fail_signal()로 LED나 핀에 알린다.
 */
#ifndef board_fail_signal
#define board_fail_signal()    ((void)0)
#endif
/**
 * \~english @brief bl1_floor(): the lowest anti-rollback level of a firmware; naming it builds the check.
 * \~korean  @brief bl1_floor()는 펌웨어의 최저 롤백 방지 수준이다.
 *           이 훅을 지정하면 검사 코드가 빌드된다.
 */
#ifdef bl1_floor
#define KW_BL1_HAS_FLOOR 1
#else
#define KW_BL1_HAS_FLOOR 0
#endif
/**
 * \~english @brief bl1_sig_check(h, payload, sig): 0 = accept.
 *           h = the header as it was checked; the sizes are h->payload_size and h->sig_size. It runs for every image: with
 *           h->sig_size == 0 there is no signature block at sig.
 * \~korean  @brief bl1_sig_check(h, payload, sig)는 0이면 허용한다.
 *           h는 검사한 그대로의 헤더이며 크기는 h->payload_size와 h->sig_size다. 모든 이미지에 호출한다. h->sig_size == 0이면
 *           sig에 서명 블록이 없다.
 */
#ifdef bl1_sig_check
#define KW_BL1_HAS_SIG 1
#else
#define KW_BL1_HAS_SIG 0
#define bl1_sig_check(h, payload, sig) 0
#endif
#if KW_CFG_BL1_SIG_REQUIRED && !KW_BL1_HAS_SIG
#error "KW_CFG_BL1_SIG_REQUIRED needs a bl1_sig_check() named in kw_soc.h or kw_board.h"
#endif

/**
 * \~english @brief Everything below runs on the core that the ROM started, in Thread mode with interrupts masked, on BL1's own
 *           stack.
 *           Results: 0 = done, -1 = failed, unless stated.
 * \~korean  @brief 이 아래는 모두 ROM이 시작한 코어에서 인터럽트를 마스킹한 채 Thread 모드로 BL1 자체 스택을 써서 실행한다.
 *           따로 명시하지 않으면 0은 완료, -1은 실패다.
 */

/**
 * \~english @brief Library (lib/).
 * \~korean  @brief 라이브러리(lib/).
 */
uint32_t kw_crc32(const void *p, uint32_t len);     /**<
     * \~english @brief CRC-32 (IEEE 802.3, as zlib) of len bytes at p; serves the watchdog every 4 KiB
     * \~korean  @brief p부터 len바이트의 CRC-32(IEEE 802.3, zlib과 같음)를 구한다.
     *           4 KiB마다 watchdog을 갱신한다.
     */
#ifdef KW_HOST_TEST
#include <string.h>                     /* the build machine's own memcpy / 빌드 머신 자체의 memcpy */
#else
void *memcpy(void *dst, const void *src, size_t n);     /**<
     * \~english @brief the compiler may call it too
     * \~korean  @brief 컴파일러도 호출할 수 있다.
     */
#endif

/**
 * \~english @brief Examines nslots (1 or 2) slots from slot0 for a firmware image, gives each its class (contract 4.1, with the
 *           trial and tried words), records the start of a trial, loads and starts the first image that passes.
 *           Writes the reject codes of slots 3 and 4. Returns only when nothing was started: the last reject code.
 * \~korean  @brief slot0부터 nslots개(1 또는 2)의 slot에서 펌웨어 이미지를 검사한다.
 *           각 slot을 분류하고(계약 4.1의 trial과 tried 워드 사용) 시험 시작을 기록한 뒤 처음 통과한 이미지를 로드해 실행한다.
 *           slot 3과 4의 거부 코드를 쓴다. 아무것도 시작하지 못했을 때만 마지막 거부 코드를 반환한다.
 */
uint32_t bl1_boot_pair(uint32_t slot0, uint32_t nslots);
/**
 * \~english @brief Leaves BL1: vector base back to the ROM, barriers, MSP = word 0 and pc = word 1 of the table at `table`, r0 =
 *           shared block, r1 = 0x4342574B.
 * \~korean  @brief BL1을 떠난다.
 *           벡터 기준 주소를 ROM으로 되돌리고 배리어를 실행한다. `table`의 워드 0은 MSP에, 워드 1은 pc에 넣는다. r0은 공유 블록,
 *           r1은 0x4342574B다.
 */
void bl1_jump(uint32_t table) __attribute__((noreturn));
/**
 * \~english @brief From the entry code: share = r0 and magic = r1 as the ROM passed them.
 * \~korean  @brief 진입 코드에서 ROM이 넘긴 그대로 share = r0, magic = r1이다.
 */
void bl1_main(uint32_t share, uint32_t magic) __attribute__((noreturn));
/**
 * \~english @brief Every exception inside BL1, and every planned return to the ROM: failure signal, reset request.
 * \~korean  @brief BL1 안의 모든 예외와 계획된 ROM 복귀에서 실패를 알리고 리셋을 요청한다.
 */
void bl1_fault(void) __attribute__((noreturn));
extern struct kw_share *bl1_share;      /**<
     * \~english @brief the shared block, or a private stand-in when the block is of a later contract
     * \~korean  @brief 공유 블록이다.
     *           블록이 더 최신 계약을 따르면 전용 대체 블록을 쓴다.
     */
extern uint32_t bl1_rom;                /**<
     * \~english @brief version of the ROM that started this BL1 (information block), 0 = unknown
     * \~korean  @brief 이 BL1을 시작한 ROM의 버전(정보 블록)이다.
     *           0이면 모른다.
     */
extern uint32_t bl1_chip;               /**<
     * \~english @brief chip id this image runs on: from the information block, else of the build
     * \~korean  @brief 이미지가 실행되는 칩 ID다.
     *           정보 블록에 없으면 빌드 값을 쓴다.
     */
extern uint32_t bl1_wdt;                /**<
     * \~english @brief watchdog seconds for a trial start: request, else KW_CFG_BL1_TRIAL_WDT_S; 0 = none
     * \~korean  @brief 시험 시작 시 watchdog 시간(초)이다.
     *           요청값이 없으면 KW_CFG_BL1_TRIAL_WDT_S를 쓰며 0이면 사용하지 않는다.
     */
#endif
