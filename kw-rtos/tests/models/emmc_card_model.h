/* Behavioural model of an eMMC device (JESD84-B51), for the models of host controllers and for a test that stands in for one.
 * It knows no controller: a controller model passes on every command, every data block and what it drives on the bus, and
 * asks for the level of DAT0. The model does what the standard says, whatever the driver above expects.
 *
 * Every call takes the virtual time `now_us` and none lets time pass. Rules that the host breaks are counted, never fatal:
 * emmc_card_violations(). Where the standard is silent, the comments say what the model does.
 *
 * Not modelled: boot operation mode, RPMB contents, HPI, locking, write protection groups, DDR, HS200 and HS400.
 * 호스트 컨트롤러 모델 또는 그 역할을 대신하는 테스트에 쓰는 eMMC 장치(JESD84-B51) 동작 모델이다. 특정 컨트롤러에 의존하지
 * 않는다. 컨트롤러 모델이 모든 명령과 데이터 블록, 버스에 구동하는 신호를 전달하고 DAT0 레벨을 묻는다. 상위 드라이버의 기대와
 * 무관하게 표준을 따른다. 모든 호출은 가상 시각 now_us를 받으며 시간 자체를 진행하지 않는다. 호스트가 규칙을 어기면
 * emmc_card_violations()로 횟수를 셀 뿐 실행을 중단하지 않는다. 표준이 명시하지 않은 동작은 주석에 적었다. 부팅 동작 모드,
 * RPMB 내용, HPI, 잠금, 쓰기 보호 그룹, DDR, HS200, HS400은 모델링하지 않는다. */
#ifndef EMMC_CARD_MODEL_H
#define EMMC_CARD_MODEL_H

#include <stdint.h>
#include "kw_sim_model.h"

#define EMMC_CHUNK_BLOCKS   16u                 /* blocks of one piece of the pool / 풀의 한 조각에 들어가는 블록 수 */
#define EMMC_CHUNK_BYTES    (EMMC_CHUNK_BLOCKS * 512u)
#define EMMC_CHUNKS_MAX     1024u               /* most pieces of a pool / 풀의 최대 조각 수 */
#define EMMC_CACHE_BLOCKS   64u                 /* blocks of the volatile cache: 256 kbit / 256 kbit 휘발성 캐시의 블록 수 */
#define EMMC_LOG_MAX        256u

/* Kind of a response, the result of emmc_card_cmd().
 * emmc_card_cmd()가 반환하는 응답 종류 */
enum { EMMC_RSP_NONE, EMMC_RSP_48, EMMC_RSP_136 };

/* States, the numbers of the device status bits 12:9. INA: the device answers nothing until its power goes.
 * 장치 상태 비트 12:9의 값에 해당하는 상태다. INA이면 전원이 끊길 때까지 아무 응답도 하지 않는다. */
enum { EMMC_IDLE, EMMC_READY, EMMC_IDENT, EMMC_STBY, EMMC_TRAN, EMMC_DATA, EMMC_RCV, EMMC_PRG, EMMC_DIS, EMMC_BTST, EMMC_SLP,
       EMMC_INA };

/* The part.
 * 부품 설정 */
struct emmc_card_cfg {
    uint32_t sec_count;             /* blocks of the user area / 사용자 영역 블록 수 */
    uint8_t *pool;                  /* storage is sparse: pieces of EMMC_CHUNK_BYTES are taken from here at the first write; a
                                     * block that was never written reads 0x00
                                     * 저장 공간은 필요한 곳만 할당한다. 처음 쓸 때 여기서 EMMC_CHUNK_BYTES 크기로 한 조각씩
                                     * 가져가며 한 번도 쓰지 않은 블록은 0x00으로 읽힌다. */
    uint32_t pool_chunks;           /* pieces in the pool, up to EMMC_CHUNKS_MAX. A write beyond them is a violation
                                     * 풀의 조각 수로 최대 EMMC_CHUNKS_MAX다. 이 범위를 넘는 쓰기는 위반이다. */
    uint8_t  boot_mult;             /* BOOT_SIZE_MULT: each boot area has 256 blocks times this
                                     * 각 부팅 영역은 BOOT_SIZE_MULT에 256을 곱한 만큼의 블록으로 구성된다. */
    uint8_t  rev;                   /* EXT_CSD_REV / EXT_CSD_REV 리비전 */
    uint8_t  device_type;           /* DEVICE_TYPE / DEVICE_TYPE 장치 유형 */
    uint8_t  byte_addressed;        /* 1: addresses are bytes (a part of at most 2 GiB)
                                     * 1이면 바이트 주소를 쓴다(최대 2 GiB인 부품). */
    uint8_t  rst_n_function;        /* RST_n_FUNCTION: only 1 makes the device obey RST_n
                                     * RST_n_FUNCTION이 1일 때만 장치가 RST_n에 반응한다. */
    uint8_t  has_cache;
    uint8_t  native_4k;             /* 1: 4 KiB sectors without emulation: no single-block commands
                                     * 1이면 에뮬레이션 없는 4 KiB 섹터를 쓰며 단일 블록 명령을 지원하지 않는다. */
    uint8_t  boot_wp;               /* bit n: boot area n + 1 is write protected, whatever BOOT_WP [173] says
                                     * 비트 n이 설정되면 BOOT_WP [173] 값에 관계없이 부팅 영역 n + 1이 쓰기 보호된다. */
};

/* Faults, all off after emmc_card_init(). A test changes them at any time. "n-th": counted from now, 0 is the next one; -1
 * is off, and a fault that has happened switches itself off.
 * emmc_card_init() 직후에는 모든 결함이 꺼져 있다. 테스트가 언제든 설정을 바꿀 수 있다. n번째는 지금부터 세며 0은 바로 다음
 * 차례, -1은 비활성이다. 한 번 발생한 결함은 자동으로 꺼진다. */
struct emmc_card_fault {
    uint32_t cmd1_busy_polls;       /* so many CMD1 are answered "not ready"; 0xFFFFFFFF: all
                                     * 이 횟수만큼 CMD1에 준비되지 않았다고 응답한다. 0xFFFFFFFF이면 항상 그렇다. */
    uint32_t busy_us;               /* length of every busy phase; 300 after the init
                                     * 매번 장치가 사용 중인 구간의 길이다. 초기화 후에는 300이다. */
    uint32_t silent_us;             /* no answer to anything for so long after power-on (ramp of the supply); without
                                     * emmc_card_power_cycle() it counts from the first call with a time
                                     * 전원을 켠 뒤 전압이 올라가는 이 시간 동안에는 아무 응답도 하지 않는다.
                                     * emmc_card_power_cycle()을 쓰지 않으면 시간이 주어진 첫 호출부터 센다. */
    int32_t  rsp_crc_cmd;           /* the n-th command is executed, its response has a bad CRC. No effect on CMD1, whose
                                     * response has none
                                     * n번째 명령을 실행하지만 응답 CRC가 틀리다. 응답에 CRC가 없는 CMD1에는 영향이 없다. */
    int32_t  silent_cmd;            /* the n-th command arrives with a bad CRC: not executed, no answer, status bit 23 later
                                     * n번째 명령의 CRC가 틀려 실행하지 않고 응답도 하지 않는다. 뒤에 상태 비트 23이 설정된다. */
    int32_t  rd_crc_block;          /* the n-th block that the device sends is corrupted on the way
                                     * 장치가 보내는 n번째 블록이 전송 중에 손상된다. */
    int32_t  wr_crc_block;          /* the n-th block that the host sends is corrupted on the way
                                     * 호스트가 보내는 n번째 블록이 전송 중에 손상된다. */
    int32_t  power_cut_block;       /* the power goes while the device programs the n-th block that the host sends; it is back
                                     * with emmc_card_power_cycle()
                                     * 장치가 호스트에서 보낸 n번째 블록을 프로그램하는 도중 전원이 끊긴다.
                                     * emmc_card_power_cycle()로 전원이 복구된다. */
    int32_t  range_err_cmd;         /* the n-th CMD17, 18, 24 or 25 is answered with ADDRESS_OUT_OF_RANGE, without data
                                     * n번째 CMD17, 18, 24 또는 25에 데이터 없이 ADDRESS_OUT_OF_RANGE로 응답한다. */
    uint32_t lost_block;            /* 1 + the number of a block, in whatever area, that a power cut has left unreadable: the device
                                     * takes the read and sends nothing, until the block is written; 0: none
                                     * 영역에 관계없이 정전으로 읽을 수 없게 된 블록의 번호에 1을 더한 값이다. 해당 블록을 다시
                                     * 쓸 때까지 장치는 읽기 요청을 받아도 데이터를 보내지 않는다. 0이면 해당 블록이 없다. */
    uint8_t  absent;                /* 1: nothing is fitted / 1이면 장치가 장착되지 않았다. */
    uint8_t  stuck_prg;             /* so many of the next programming phases never end; 0xFF: all. A reset ends one
                                     * 다음 프로그램 단계 중 이 개수만큼은 끝나지 않는다. 0xFF이면 항상 그렇다. 리셋하면 한
                                     * 단계가 끝난다. */
    uint8_t  switch_error_index;    /* every CMD6 for this byte of EXT_CSD fails with SWITCH_ERROR; 0: off
                                     * EXT_CSD의 이 바이트를 대상으로 한 모든 CMD6이 SWITCH_ERROR로 실패한다. 0이면 꺼진다. */
    uint8_t  ignore_rst_n;          /* 1: the pin is not wired / 1이면 핀이 연결되지 않았다. */
    uint8_t  flush_fails;           /* 1: every flush of the cache ends with the general error, status bit 19
                                     * 1이면 모든 캐시 플러시가 일반 오류(상태 비트 19)로 끝난다. */
    uint8_t  flush_loses;           /* 1: the next flush with something to store does so, and what was cached is lost
                                     * 1이면 저장할 데이터가 있는 다음 플러시에서 같은 오류가 나고 캐시 데이터도 사라진다. */
    uint8_t  not_ready;             /* so many of the next CMD13 in the transfer state are answered without READY_FOR_DATA
                                     * 전송 상태에서 다음 CMD13 중 이 개수만큼은 READY_FOR_DATA 없이 응답한다. */
    uint8_t  broken_line_mask;      /* bit n: DATn is stuck: every block on a width that uses it is corrupted
                                     * 비트 n은 DATn이 고정됐음을 뜻한다. 해당 라인을 사용하는 버스 폭에서는 모든 블록이
                                     * 손상된다. */
};

/* One line of the log.
 * 로그 한 줄 */
struct emmc_card_event {
    uint64_t us;
    uint32_t arg;                   /* command: its argument / 명령일 때는 해당 인자 */
    uint32_t hz;                    /* clock after the event / 이벤트 후의 클록 */
    uint8_t  what;                  /* 0 to 63: a command, whether it was answered or not; EMMC_EV_*
                                     * 0~63은 응답 여부와 무관하게 명령이다. 그 외에는 EMMC_EV_*를 쓴다. */
    uint8_t  rsp;                   /* command: EMMC_RSP_* / 명령이면 EMMC_RSP_* 응답 */
    uint8_t  width, hs;             /* bus after the event / 이벤트 후의 버스 상태 */
};
#define EMMC_EV_BUS    0x80u        /* emmc_card_bus() / emmc_card_bus() 호출 */
#define EMMC_EV_RST_N  0x81u        /* a pulse on RST_n, obeyed or not / 장치의 반응 여부와 관계없이 RST_n에 들어온 펄스 */
#define EMMC_EV_POWER  0x82u        /* emmc_card_power_cycle() / emmc_card_power_cycle() 호출 */

/* The device. A test uses the members above the line; the rest belongs to the model.
 * 장치 구조체다. 테스트는 구분선 위의 멤버를 쓰고 나머지는 모델이 관리한다. */
struct emmc_card {
    struct emmc_card_fault fault;
    /* NULL, or called at the start of every command, before a fault is looked at: a test arms faults here, or disturbs.
     * NULL이 아니면 명령을 시작할 때마다 결함을 확인하기 전에 호출한다. 여기서 테스트가 결함을 설정하거나 동작을 방해한다. */
    void (*hook)(void *arg, struct emmc_card *c, uint8_t index, uint32_t cmd_arg);
    void *hook_arg;
    const char *what;               /* the last violation, NULL: none / 마지막 위반이다. NULL이면 위반이 없다. */
    struct emmc_card_event log[EMMC_LOG_MAX];   /* the first events since emmc_card_log_clear(), oldest first
                                                 * emmc_card_log_clear() 이후 처음 발생한 이벤트를 오래된 순서로 기록한다. */
    uint32_t nlog;                  /* events since then, also those that found no room
                                     * 공간이 없어 기록하지 못한 것까지 포함해 그 뒤에 발생한 이벤트 수 */
    uint32_t commands[64];          /* commands since then, by index / 그 뒤의 인덱스별 명령 수 */
    struct emmc_card_event before;  /* hz, width, hs: the bus at that moment / hz, width, hs는 해당 시점의 버스 상태다. */
    /* ---------------------------------------------------------------------------------------------------------------- */
    const struct kw_sim_env *env;
    struct emmc_card_cfg cfg;
    uint8_t  ext_csd[512];
    uint32_t cid[4], csd[4];
    uint64_t now, on_since, busy_until;
    uint32_t violations;
    uint32_t hz;
    uint8_t  width, hs;
    uint8_t  powered, on_known;
    uint8_t  state;
    uint8_t  busy, stuck;           /* DAT0 is low; this phase has no end
                                     * 각각 DAT0이 Low인 상태와 이 단계가 끝나지 않는 상태를 뜻한다. */
    uint8_t  clock_moved, slow_set; /* the clock changed while busy; it was set to 400 kHz or less since the last command
                                     * 각각 사용 중에 클록이 바뀌었는지, 마지막 명령 이후 400 kHz 이하로 설정됐는지를 나타낸다. */
    uint8_t  fresh;                 /* neither CMD0 nor CMD1 since the power came
                                     * 전원을 켠 뒤 CMD0과 CMD1이 한 번도 오지 않았다. */
    uint64_t clock_since;           /* the clock has its rate since then / 이 시점부터 현재 클록 주파수를 사용했다. */
    uint64_t quiet_since;           /* end of the last transaction: a response, a block, a busy phase
                                     * 마지막 트랜잭션의 끝이다. 응답, 블록, 사용 중 구간 중 하나다. */
    uint16_t rca;
    uint32_t latched;               /* error bits for the next R1 / 다음 R1에 넣을 오류 비트 */
    uint32_t cmd1_arg;
    uint32_t otp_done;              /* bit n: one-time bits of cell n are programmed
                                     * 비트 n은 셀 n의 일회용 비트를 이미 프로그램했다는 뜻이다. */
    uint32_t count;                 /* argument of the CMD23 before this command / 이 명령 전에 받은 CMD23의 인자 */
    uint8_t  count_valid, count_told;   /* the host knows that CMD23 succeeded / 호스트가 CMD23 성공을 알고 있다. */
    uint8_t  xfer_csd, xfer_rel, xfer_wp, xfer_drop, xfer_single;
    uint8_t  area;                  /* of the transfer / 전송 대상 영역 */
    uint32_t next, left;            /* block; blocks to go, 0xFFFFFFFF: until CMD12
                                     * 블록 번호와 남은 블록 수다. 0xFFFFFFFF이면 CMD12가 올 때까지 계속한다. */
    uint32_t erase_from, erase_to;
    uint8_t  erase_step;
    uint8_t  forbid_area;           /* emmc_card_forbid() / emmc_card_forbid() 설정 */
    uint32_t forbid_lo, forbid_hi;
    uint32_t nchunks;
    uint32_t chunk[EMMC_CHUNKS_MAX];        /* area << 28 | number of the piece / area << 28 | 조각 번호 */
    uint32_t ncached;               /* what the medium still holds of blocks that are only in the cache, oldest first
                                     * 캐시에만 갱신된 블록 중 매체에 남아 있는 기존 데이터를 오래된 순서로 저장한다. */
    uint32_t cached[EMMC_CACHE_BLOCKS];
    uint8_t  old[EMMC_CACHE_BLOCKS][512];
};

/* ---- set-up ----------------------------------------------------------------------------------------------------------
 * 설정 */
/* Power-on state of a part, nothing written yet, faults off, log empty. cfg is copied, its pool must stay.
 * 전원을 켠 직후의 부품 상태다. 아직 기록한 데이터가 없고 결함은 꺼져 있으며 로그는 비어 있다. cfg는 복사하지만 해당 풀은 계속
 * 유지해야 한다. */
void emmc_card_init(struct emmc_card *c, const struct emmc_card_cfg *cfg);
/* The parts of the test plan, as emmc_card_init():
 *   'A'  5.1 part of 30,535,680 blocks, sector addressed, boot areas of 1,024 blocks, HS 52 MHz, no RST_n, no cache
 *   'B'  4.41 part of 1 GiB, byte addressed, HS at 26 MHz, no boot areas, no reliable write
 *   'C'  A with power classes: 52 MHz needs 1 (8 bit) or 3 (4 bit), 26 MHz 2
 * 테스트 계획의 부품을 emmc_card_init()처럼 초기화한다. 'A'는 5.1 부품으로 30,535,680블록, 섹터 주소, 각각 1,024블록인 부팅
 * 영역, HS 52 MHz를 사용하며 RST_n과 캐시가 없다. 'B'는 1 GiB의 4.41 부품으로 바이트 주소와 HS 26 MHz를 사용하며 부팅 영역과
 * 신뢰성 쓰기가 없다. 'C'는 A에 전력 등급을 추가했다. 52 MHz에서는 1(8비트) 또는 3(4비트)이 필요하고 26 MHz에서는 2가
 * 필요하다. */
void emmc_card_fixture(struct emmc_card *c, char part, uint8_t *pool, uint32_t pool_chunks);
/* The 512 bytes of EXT_CSD as the device holds them: byte 183 is the width in force, though CMD8 reads it as 0. A test may
 * patch what the init computed, before the first command.
 * 장치에 저장된 EXT_CSD 512바이트다. 바이트 183은 CMD8에서 0으로 읽혀도 실제 적용 중인 버스 폭을 담고 있다. 테스트는 첫 명령
 * 전에 초기화에서 계산한 값을 수정할 수 있다. */
uint8_t  *emmc_card_ext_csd(struct emmc_card *c);
/* CSD and CID, four words each: [3] = bits 127:96 ... [0] = bits 31:0. May be patched likewise.
 * CSD와 CID는 각각 네 워드다. [3] = 비트 127:96부터 [0] = 비트 31:0까지이며 마찬가지로 수정할 수 있다. */
uint32_t *emmc_card_csd(struct emmc_card *c);
uint32_t *emmc_card_cid(struct emmc_card *c);
/* What the medium and the cache hold of a block, area 0 to 2, without a command. poke: a violation when the pool is full.
 * 명령 없이 영역 0~2의 한 블록에 대해 매체와 캐시에 있는 내용을 다룬다. 풀이 가득 찼을 때 poke하면 위반이다. */
void emmc_card_peek(const struct emmc_card *c, uint32_t area, uint32_t block, uint8_t out[512]);
void emmc_card_poke(struct emmc_card *c, uint32_t area, uint32_t block, const uint8_t in[512]);

/* ---- the bus, for a controller model ---------------------------------------------------------------------------------
 * 컨트롤러 모델용 버스 */
/* What the controller drives from now on: card clock in Hz (0: stopped), data lines in use (1, 4, 8), high-speed timing.
 * 지금부터 컨트롤러가 구동할 카드 클록 주파수(Hz, 0이면 정지), 사용 중인 데이터 라인 수(1, 4, 8), 고속 타이밍 */
void emmc_card_bus(struct emmc_card *c, uint32_t hz, uint8_t width, uint8_t hs);
/* One command. Returns EMMC_RSP_*. 48-bit response: resp[0] = its 32 payload bits, the others 0. 136 bits: resp[3] = bits
 * 127:96 ... resp[0] = bits 31:0 of CID or CSD. *crc_ok = 0: the CRC7 of the response is wrong, always so for CMD1, whose
 * response has neither a CRC nor the command index; the index of a 136-bit response is no command index either.
 * 명령 하나를 처리하고 EMMC_RSP_*를 반환한다. 48비트 응답은 resp[0]에 페이로드 32비트를 넣고 나머지는 0이다. 136비트 응답은
 * CID 또는 CSD의 비트 127:96을 resp[3]에, 비트 31:0을 resp[0]에 넣는 순서다. *crc_ok = 0이면 응답의 CRC7이 틀렸다. CMD1
 * 응답에는 CRC와 명령 인덱스가 없어서 항상 0이다. 136비트 응답의 인덱스도 명령 인덱스가 아니다. */
int  emmc_card_cmd(struct emmc_card *c, uint8_t index, uint32_t arg, uint32_t resp[4], int *crc_ok, uint64_t now_us);
/* The next block that the device sends. 1; 0: it sends none; -1: the block has arrived, but its CRC16 is wrong.
 * 장치가 보내는 다음 블록이다. 정상이면 1, 보내지 않으면 0, 도착했지만 CRC16이 틀리면 -1이다. */
int  emmc_card_read_block(struct emmc_card *c, uint8_t out[512], uint64_t now_us);
/* The next block that the host sends; only while DAT0 is high, since the device is busy after every block. Returns the CRC
 * status: 2 accepted, 5 CRC error (this block and the rest are dropped: CMD12), 0 none: the device takes no data.
 * 호스트가 보내는 다음 블록이다. 블록마다 장치가 사용 중이 되므로 DAT0이 High일 때만 보낸다. CRC 상태를 반환한다. 2는 수락,
 * 5는 CRC 오류(현재 블록과 나머지를 버리므로 CMD12 필요), 0은 상태가 없으며 장치가 데이터를 받지 않는 경우다. */
int  emmc_card_write_block(struct emmc_card *c, const uint8_t in[512], uint64_t now_us);
/* 1: the device holds DAT0 low. It lets go only while the card clock runs.
 * 1이면 장치가 DAT0을 Low로 유지한다. 카드 클록이 동작할 때만 놓는다. */
int  emmc_card_dat0_low(struct emmc_card *c, uint64_t now_us);
/* A pulse on RST_n.
 * RST_n에 펄스를 보낸다. */
void emmc_card_rst_n(struct emmc_card *c, uint64_t now_us);

/* ---- the test ----------------------------------------------------------------------------------------------------------
 * 테스트 */
/* Power off and on: volatile settings, cache and state are gone.
 * 전원을 껐다 켜면 휘발성 설정과 캐시, 상태가 사라진다. */
void emmc_card_power_cycle(struct emmc_card *c, uint64_t now_us);
void emmc_card_log_clear(struct emmc_card *c);
/* No write, erase, trim or discard may touch the blocks [lo, hi) of this area from now on, whatever the driver believes; lo == hi:
 * all may. One range at a time.
 * 지금부터 드라이버의 판단과 관계없이 이 영역의 [lo, hi) 블록에는 쓰기, 지우기, trim, discard를 할 수 없다. lo == hi이면 모두
 * 허용한다. 한 번에 한 범위만 지정한다. */
void emmc_card_forbid(struct emmc_card *c, uint32_t area, uint32_t lo, uint32_t hi);
/* The host has kept back the transfer that its last CMD23 has announced, and says so here: the next command may be another one. The
 * device drops the count then (JESD84-B51: it holds for the very next command), and without this it is a violation.
 * 호스트가 마지막 CMD23에서 예고한 전송을 보류했음을 여기서 알리면 다음에는 다른 명령을 보낼 수 있다. 그러면 장치가 개수를
 * 버린다(JESD84-B51에 따라 바로 다음 명령에만 유효). 이 통지가 없으면 위반이다. */
void emmc_card_no_transfer(struct emmc_card *c);
/* Rules that the host has broken so far; c->what names the last one:
 *   - CMD17, 18, 24, 25, 35 or 36 with an address behind the end of the selected area, or a CMD23 count that runs over it. The
 *     device answers as the standard says, ADDRESS_OUT_OF_RANGE, but a driver has to know better
 *   - a range of an erase whose end lies before its start; CMD36 or 38 out of order
 *   - what emmc_card_forbid() names
 *   - a command or a block without a clock; a clock above 400 kHz before the end of CMD3, or above what the timing in
 *     EXT_CSD [185], DEVICE_TYPE and TRAN_SPEED allow
 *   - a block on another width or timing than the device was switched to (it is corrupted, too)
 *   - a command other than CMD12 and CMD13, or a block, while DAT0 is low; a clock that was stopped or changed while DAT0
 *     was low. Allowed is one sequence, for a device that is stuck: the clock is set to 400 kHz or less, and CMD0 follows as
 *     the next command
 *   - a clock that was stopped or changed within 8 clocks of a transaction
 *   - the first CMD0 or CMD1 after power-on within 1 ms or 74 clocks of the start of the clock
 *   - a command between CMD23 and CMD18 or CMD25, unless the host saw the CMD23 fail
 *   - CMD1 that is repeated with another argument; CMD0 with an argument
 *   - CMD6 for a byte that is read-only or can be programmed once only; for byte 179 in the write-byte mode, or naming other
 *     bits than 2:0 (the boot source); selecting the RPMB
 *   - a reliable write on a device without EN_REL_WR
 *   - a command that changes a device for good and that no host here has a use for: CMD4, 15, 26 to 29, 42, 56, those of the
 *     manufacturers (60 to 63), and CMD38 with an argument other than 0, 1 and 3
 *   - a write that found the pool full
 * 지금까지 호스트가 어긴 규칙이며 c->what이 마지막 위반을 가리킨다. CMD17, 18, 24, 25, 35, 36의 주소나 CMD23의 개수가 선택한
 * 영역 끝을 넘으면 위반이다. 장치는 표준대로 ADDRESS_OUT_OF_RANGE를 반환하지만 드라이버가 먼저 막아야 한다. 삭제 범위의 끝이
 * 시작보다 앞서거나 CMD36 또는 38의 순서가 틀린 경우, emmc_card_forbid()가 금지한 동작도 포함한다. 클록 없이 명령이나 블록을
 * 보내거나 CMD3이 끝나기 전에 400 kHz를 넘기거나 EXT_CSD [185]의 타이밍과 DEVICE_TYPE, TRAN_SPEED가 허용하는 주파수를 초과해도
 * 위반이다. 장치에 설정한 폭이나 타이밍과 다르게 블록을 전송하면 위반이며 블록도 손상된다. DAT0이 Low인 동안 CMD12와 CMD13
 * 외의 명령이나 블록을 보내거나 클록을 멈추거나 변경하면 안 된다. 멈춘 장치에 한해 클록을 400 kHz 이하로 설정한 뒤 바로 다음
 * 명령으로 CMD0을 보내는 순서는 허용한다. 트랜잭션 이후 8클록 이내에 클록을 멈추거나 바꿔도 안 된다. 전원을 켠 후 첫 CMD0 또는
 * CMD1이 클록 시작 후 1 ms 또는 74클록 이내에 오면 위반이다. 호스트가 CMD23의 실패를 확인한 경우 외에는 CMD23과 CMD18 또는
 * CMD25 사이에 다른 명령이 오면 안 된다. 다른 인자로 CMD1을 반복하거나 CMD0에 인자를 넣어도 안 된다. 읽기 전용 또는 한 번만
 * 프로그램할 수 있는 바이트에 CMD6을 보내거나 바이트 179를 바이트 쓰기 모드로 변경하거나 비트 2:0 이외의 비트(부팅 소스)를
 * 지정하거나 RPMB를 선택하면 위반이다. EN_REL_WR이 없는 장치의 신뢰성 쓰기도 금지한다. 장치를 영구적으로 바꾸며 여기서는
 * 호스트가 쓸 일이 없는 명령도 금지한다. CMD4, 15, 26~29, 42, 56, 제조사 명령(60~63), 인자가 0, 1, 3 이외인 CMD38이 해당한다.
 * 풀이 가득 찬 상태에서 쓰기도 위반이다. */
uint32_t emmc_card_violations(const struct emmc_card *c);

/* ---- as a model without registers --------------------------------------------------------------------------------------
 * 레지스터가 없는 모델로 사용 */
/* For a host that creates its models by description (tests/emu); a controller model gets the object as link[0]. The card is
 * the first member.
 * 설명에 따라 모델을 만드는 호스트(tests/emu)용이다. 컨트롤러 모델은 link[0]으로 이 객체를 받는다. 카드가 첫 번째 멤버다. */
struct emmc_card_model {
    struct emmc_card card;
    uint8_t pool[256u * EMMC_CHUNK_BYTES];
};
/* cfg->param[0]: the part, 'A' to 'C'; 0 is 'A'. Violations are also reported to the host of the model.
 * cfg->param[0]은 'A'~'C' 중 하나인 부품을 뜻하며 0은 'A'다. 위반은 모델의 호스트에도 보고한다. */
void emmc_card_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
extern const struct kw_sim_model_desc emmc_card_model_desc;

#endif /* EMMC_CARD_MODEL_H / EMMC_CARD_MODEL_H 헤더 가드 */
