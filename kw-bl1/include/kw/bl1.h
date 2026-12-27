/**
 * @file
 * \~english @brief kw-bl1: the header that every source file of BL1 includes first: the facts and options of the build, the
 *           defaults of the chip and board hooks, and every function that one source file of BL1 offers to another.
 *
 *           BL1 is the second boot stage. The ROM loads it into the end of code RAM; it picks a firmware image from storage,
 *           loads it below itself and jumps to it. "Contract" in the comments is the written boot contract 1.0 between ROM code,
 *           BL1 and firmware; "contract 2.3" is its section 2.3 (doc/boot-contract.md).
 * \~korean  @brief kw-bl1의 모든 소스 파일이 가장 먼저 포함하는 헤더다.
 *           빌드에 쓰는 하드웨어 정보와 옵션, 칩과 보드 훅의 기본값, BL1 소스 파일끼리 호출하는 함수를 모두 담는다. BL1은 두 번째
 *           부팅 단계다. ROM이 BL1을 코드 RAM 끝에 올리면 BL1이 저장 장치에서 펌웨어 이미지를 골라 자신보다 낮은 주소에 올리고
 *           그곳으로 점프한다. 주석의 ‘계약’은 ROM 코드, BL1, 펌웨어 간의 부팅 계약 1.0이고 ‘계약 2.3’은 그 문서의
 *           2.3절이다(doc/boot-contract.md).
 */
#ifndef KW_BL1_H
#define KW_BL1_H
#include <devicetree_generated.h>       /* KW_DT_*: the hardware of the board, from its devicetree
                                         * KW_DT_*는 devicetree에서 가져온 보드 하드웨어 정보다. */
#include <kw/kw_config.h>               /* KW_CFG_*: the software options / KW_CFG_*는 소프트웨어 옵션이다. */
#include <kw_soc.h>                     /* hook functions of the chip and of the board; the include path decides which
                                         * 칩과 보드의 훅 함수는 include 경로에 따라 결정된다. */
#include <kw_board.h>
#include <kw/reg.h>                     /* rd32() ... wr8(), ram_ptr(), TMO() / rd32()부터 wr8()까지와 ram_ptr(), TMO() */
#include <kw/boot_share.h>              /* numbers and structures of the contract / 계약에서 정한 숫자와 구조체 */
#include <kw/layout.h>                  /* KW_BL1_BASE / KW_BL1_BASE 정의 */
#include <kw/arch.h>                    /* kw_arch_reset() / kw_arch_reset() 선언 */
#include <kw/drivers/clock.h>           /* kw_clock_init() / kw_clock_init() 선언 */
#include <kw/drivers/watchdog.h>        /* kw_wdt_feed(), for every loop that can wait; kw_wdt_arm()
                                         * 대기할 수 있는 모든 루프에서 쓰는 kw_wdt_feed()와 kw_wdt_arm() */

#define SHARE bl1_share

/**
 * \~english @brief Hooks of chip and board.
 *           kw_soc.h or kw_board.h names the ones it implements by a macro of the same name; the rest get these defaults. A hook
 *           that is not named here does not exist.
 * \~korean  @brief 칩과 보드의 훅이다.
 *           kw_soc.h 또는 kw_board.h에서 구현한 훅은 같은 이름의 매크로로 지정하고 나머지는 이 기본값을 쓴다. 여기에 없는 훅은
 *           없다.
 */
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
 * \~english @brief soc_emmc_clock_on(): clock and block reset of the eMMC host; on DW MSHC also the phase of the drive clock.
 * \~korean  @brief soc_emmc_clock_on()은 eMMC 호스트의 클록과 블록 리셋을 처리한다.
 *           DW MSHC에서는 구동 클록 위상도 설정한다.
 */
#ifndef soc_emmc_clock_on
#define soc_emmc_clock_on()   ((void)0)
#endif
/**
 * \~english @brief soc_emmc_glue(): DWC_mshc only, after its reset: vendor area; card detect, where the SoC does not tie it.
 * \~korean  @brief soc_emmc_glue()는 DWC_mshc 리셋 후에만 쓴다.
 *           벤더 영역을 설정하고 SoC가 카드 감지 신호를 고정하지 않으면 이 신호도 처리한다.
 */
#ifndef soc_emmc_glue
#define soc_emmc_glue()       ((void)0)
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
 * \~english @brief 1 = the n units from start on lie inside [0, limit).
 *           Nothing is added, so nothing can wrap.
 * \~korean  @brief start부터 n개 단위가 [0, limit) 안에 있으면 1이다.
 *           덧셈을 하지 않아 값이 넘쳐 돌아갈 일이 없다.
 */
static inline int span_ok(uint32_t start, uint32_t n, uint32_t limit)
{
    return start <= limit && n <= limit - start;
}
/**
 * \~english @brief A function of one file that the host tests call directly too: a check behind another check is reached in no
 *           other way.
 * \~korean  @brief 한 파일 안에서만 쓰지만 호스트 테스트에서도 직접 호출하는 함수다.
 *           그래야만 앞선 검사에 가려진 다음 검사에 도달할 수 있다.
 */
#ifdef KW_HOST_TEST
#define KW_HOST_STATIC
#else
#define KW_HOST_STATIC static
#endif

/**
 * \~english @brief Library (lib/).
 * \~korean  @brief 라이브러리(lib/).
 */
uint32_t kw_crc32(const void *p, uint32_t len);     /**<
     * \~english @brief CRC-32 (IEEE 802.3, as zlib) of len bytes at p; serves the watchdog every 4 KiB
     * \~korean  @brief p부터 len바이트의 CRC-32(IEEE 802.3, zlib과 같음)를 구한다.
     *           4 KiB마다 watchdog을 갱신한다.
     */
void kw_delay_ms(uint32_t ms);                      /**<
     * \~english @brief at least ms milliseconds at the clock BL1 has set; serves the watchdog once per ms
     * \~korean  @brief BL1이 설정한 클록에서 최소 ms밀리초 동안 기다린다.
     *           1 ms마다 watchdog을 갱신한다.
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
extern uint8_t bl1_blk[512] __attribute__((aligned(4)));     /**<
     * \~english @brief the one block buffer: a header block, then a state block
     * \~korean  @brief 하나뿐인 블록 버퍼다.
     *           헤더 블록을 담은 뒤 상태 블록을 담는다.
     */

/**
 * \~english @brief Medium layer (subsys/boot/bl1_medium.c).
 * \~korean  @brief 매체 계층(subsys/boot/bl1_medium.c).
 */
uint32_t medium_cur(void);              /**<
     * \~english @brief the medium opened last (KW_MEDIUM_*); 0 when the two copies of it differ
     * \~korean  @brief 마지막으로 연 매체(KW_MEDIUM_*)다.
     *           두 사본이 다르면 0이다.
     */
int  medium_open(uint32_t medium);      /**<
     * \~english @brief KW_MEDIUM_*: start it from reset, whatever the ROM left; -1 absent or not built in
     * \~korean  @brief KW_MEDIUM_* 매체를 ROM이 남긴 상태와 관계없이 리셋부터 시작한다.
     *           매체가 없거나 빌드에 빠졌으면 -1이다.
     */
/**
 * \~english @brief n blocks from block blk of slot 3 / 4 (0 = stream); -1 without any access for another slot or a block outside
 *           of it.
 * \~korean  @brief slot 3 또는 4의 블록 blk부터 n개 블록을 읽는다(0은 스트림).
 *           다른 slot이거나 범위 밖 블록이면 접근하지 않고 -1을 반환한다.
 */
int  medium_read(uint32_t slot, uint32_t blk, uint32_t n, uint8_t *dst);
/**
 * \~english @brief Stores the 4 bytes at offset off of bl1_blk in the state block, block 1 of the slot: NOR programs them (bits
 *           only clear), eMMC reads the block again, changes them and writes it.
 *           The caller reads back. -1 without any access when off is not the place of a tried word or the slot is not 3 or 4: BL1
 *           writes nothing else (contract 4.2).
 * \~korean  @brief bl1_blk의 오프셋 off에 있는 4바이트를 slot의 블록 1인 상태 블록에 저장한다.
 *           NOR는 해당 바이트를 프로그램하고 비트는 지울 수만 있다. eMMC는 블록을 다시 읽고 수정해 쓴다. 호출자가 다시 읽어
 *           확인한다. off가 tried 워드 위치가 아니거나 slot이 3 또는 4가 아니면 접근 없이 -1을 반환한다. BL1은 그 밖에는 아무것도
 *           쓰지 않는다(계약 4.2).
 */
int  medium_mark(uint32_t slot, uint32_t off);
/**
 * \~english @brief 1: this NOR shows the header h of the slot a second time, half of the slots further on, so it is smaller than
 *           they are; or it could not be asked.
 *           0: not so, and every medium that is no NOR. Overwrites bl1_blk.
 * \~korean  @brief NOR에서 전체 slot 영역의 절반만큼 뒤에 slot 헤더 h가 다시 보이면 NOR가 slot 영역보다 작으므로 1이다.
 *           확인할 수 없어도 1이다. 그 밖의 경우와 NOR가 아닌 매체는 0이다. bl1_blk를 덮어쓴다.
 */
int  medium_repeats(uint32_t slot, const struct kw_img_hdr *h);
void medium_close(void);                /**<
     * \~english @brief before the jump: eMMC CMD0; stream: sends 'K'
     * \~korean  @brief 점프 전에 eMMC에는 CMD0을, 스트림에는 'K'를 보낸다.
     */

/**
 * \~english @brief Own recovery stream (subsys/stream/stream.c, only with KW_DT_BOOT_STREAM) on the UART that the board calls
 *           kw,recovery-uart.
 * \~korean  @brief 보드가 kw,recovery-uart로 지정한 UART의 자체 복구 스트림이다(subsys/stream/stream.c, KW_DT_BOOT_STREAM을 쓸
 *           때만).
 */
void stream_open(void);                 /**<
     * \~english @brief UART on
     * \~korean  @brief UART를 켠다.
     */
int  stream_read(uint32_t blk, uint8_t *dst);   /**<
     * \~english @brief block blk, asked for with '?'
     * \~korean  @brief '?'로 요청한 블록 blk
     */
#endif
