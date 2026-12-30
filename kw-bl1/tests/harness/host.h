/* kw-bl1 host tests: what the parts of the harness offer each other and the tests.
 *
 * The unchanged sources of BL1 are compiled with KW_HOST_TEST: every register access arrives in bus.c, which hands it
 * to the model of the device at that address; RAM is two arrays; a jump, a reset request or a power cut leaves
 * bl1_main() by longjmp. The models are strict: whatever a real device would punish or the contract forbids (a FIFO
 * read when it is empty, an erase, a write outside a tried word) fails the test at once.
 *
 * A test: opt_default(), use_medium(), put_image() into the slots, rom_block() as the ROM leaves it, run(), expect_*().
 * run() itself checks after every start what must always hold: see check_after() in bus.c.
 * kw-bl1 호스트 테스트에서 테스트 환경의 각 부분이 서로에게, 또 테스트에 제공하는 기능이다. BL1 소스를 변경 없이
 * KW_HOST_TEST로 컴파일한다. 모든 레지스터 접근은 bus.c에서 해당 주소의 장치 모델로 넘긴다. RAM은 배열 두 개로 구성한다. 점프,
 * 리셋 요청, 전원 차단 시 longjmp로 bl1_main()에서 빠져나온다. 모델은 엄격하다. 빈 FIFO 읽기, 지우기, 시도 표시 워드 밖에
 * 쓰기처럼 실제 장치에서 문제가 되거나 규약이 금지하는 동작이 있으면 즉시 테스트를 실패로 처리한다. 테스트는 opt_default(),
 * use_medium(), slot에 put_image(), ROM이 남기는 rom_block(), run(), expect_*() 순으로 진행한다. run() 자체도 매번 시작 뒤
 * 항상 성립해야 하는 조건을 검사한다. bus.c의 check_after()를 참조한다. */
#ifndef HOST_H
#define HOST_H
#include <kw/bl1.h>
#include "options.h"

/* ---- result of a test (main.c) ----
 * 테스트 결과(main.c) */
void t_case(const char *fmt, ...) __attribute__((format(printf, 1, 2)));    /* counts a case, names it in failures
     * 케이스 수를 세고 실패하면 이름을 표시한다. */
void t_fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define CHECK(cond, ...) do { if (!(cond)) t_fail(__VA_ARGS__); } while (0)

/* ---- options ----
 * 옵션 */
void opt_default(void);                 /* the reference board; also resets the knobs of all models
                                         * 참조 보드를 설정하고 모든 모델의 조절값도 초기화한다. */
int  use_medium(uint32_t medium);       /* 1 eMMC boot areas, 2 eMMC user area, 3 NOR; 0 = not in this build
                                         * 1은 eMMC 부팅 영역, 2는 eMMC 사용자 영역, 3은 NOR다. 0이면 이 빌드에 없다. */
int  use_trials(uint32_t n);            /* 0 = not in this build / 0이면 이 빌드에 없다. */

/* ---- one start of BL1 (bus.c) ----
 * BL1 시작 한 번(bus.c) */
extern uint32_t mmc_state[2];                                           /* mmc_core.c: KW_HOST_STATIC
     * mmc_core.c의 KW_HOST_STATIC */
extern uint32_t medium_is[2];                                           /* bl1_medium.c: the same / bl1_medium.c도 같다. */

enum { OUT_JUMP = 1, OUT_RESET, OUT_ROUNDS, OUT_CUT, OUT_HANG, OUT_BACK };
struct run {
    int out;                            /* OUT_*: how bl1_main() was left / OUT_*는 bl1_main()에서 빠져나온 방식을 나타낸다. */
    uint32_t entry;                     /* OUT_JUMP: argument of bl1_jump() / OUT_JUMP인 경우 bl1_jump()의 인수 */
    uint32_t rounds;                    /* calls of board_fail_signal(): 0 = started in the first round
                                         * board_fail_signal() 호출 횟수. 0이면 첫 번째 시도에서 시작했다. */
    uint32_t max_rounds;                /* set by a test: leave with OUT_ROUNDS after so many
                                         * 테스트가 설정한 횟수에 이르면 OUT_ROUNDS로 빠져나온다. */
    uint32_t r0, r1;                    /* what BL1 finds in its registers / BL1이 레지스터에서 읽는 값 */
    uint32_t starts;                    /* starts whose RAM was checked, over the whole program
                                         * 프로그램 전체에서 RAM을 확인한 시작 횟수 */
};
extern struct run run_;
extern uint8_t code_ram[], data_ram[];
struct kw_share *share(void);
void rom_block(uint32_t medium, uint32_t bl1_slot, uint32_t bl1_how, uint32_t flags);   /* information block of the ROM
     * ROM의 정보 블록 */
void run_part(void (*part)(void));      /* like run(), with a function of the test that calls functions of BL1; OUT_BACK
                                         * 테스트 함수가 BL1의 함수를 호출한다는 점 외에는 run()과 같다. OUT_BACK으로 끝난다. */
uint32_t device_accesses(void);         /* register accesses of this start: "refused" means that this number stays
                                         * 이번 시작의 레지스터 접근 횟수다. "거부"는 이 수가 그대로임을 뜻한다. */
/* The judge: an access that no guard should have let through, to a place of a medium or to RAM. It is a failure, ends the start
 * and is counted by itself, so that a test can tell it from a wrong reject code (tests/tools/test_guard_mutants.py).
 * 보호 검사를 통과하면 안 되는 매체 위치나 RAM 접근을 판정한다. 실패로 처리해 시작을 중단하고 별도로 집계하므로 테스트가
 * 잘못된 거부 코드와 구분할 수 있다(tests/tools/test_guard_mutants.py). */
void forbidden(const char *what, uint32_t a, uint32_t b, uint32_t c) __attribute__((noreturn));
extern uint32_t forbidden_accesses;
extern uint32_t only_slot;              /* payload may be read from this slot only; 0 = from both
                                         * 페이로드를 이 slot에서만 읽을 수 있다. 0이면 양쪽 모두 허용한다. */
void seal_block(void);                  /* renews its CRC after a test changed a field
                                         * 테스트가 필드를 바꾼 뒤 CRC를 갱신한다. */
void request(uint32_t cmd);             /* a valid request; without a call the words hold garbage
                                         * 유효한 요청이다. 호출하지 않으면 워드에 쓰레기 값이 남는다. */
void run(void);
void expect_start(uint32_t slot, uint32_t how);
void expect_rejects(uint32_t slot3, uint32_t slot4);
void expect_reset(uint32_t rounds);     /* reset request after so many fruitless rounds
                                         * 성과 없이 이 횟수만큼 반복한 뒤 리셋을 요청한다. */
double now_ms(void);                    /* time in this start, at the fastest polling the chip can do
                                         * 칩이 가능한 가장 빠른 속도로 폴링할 때 이번 시작에 걸리는 시간 */

/* What happened, in order. Reads and writes name the slot and the block inside it.
 * 발생한 일을 순서대로 기록한다. 읽기와 쓰기는 slot과 그 안의 블록을 지정한다. */
enum { EV_READ = 1, EV_WRITE, EV_FIX, EV_OPCODE };
struct ev { uint8_t kind, slot; uint16_t n; };
extern struct ev ev[];
extern uint32_t ev_n;
void ev_add(uint32_t kind, uint32_t slot, uint32_t n);
uint32_t ev_count(uint32_t kind, uint32_t slot);        /* slot 0 = any / slot 0이면 어느 것이든 허용한다. */
int  ev_find(uint32_t from, uint32_t kind, uint32_t slot, uint32_t first, uint32_t last);   /* index, -1 = none
     * 인덱스. -1이면 없다. */

void cut_power(void) __attribute__((noreturn));         /* a model: the supply is gone; run() returns OUT_CUT
                                                         * 모델에서 전원 공급이 끊겼다. run()은 OUT_CUT을 반환한다. */

/* ---- storage and images (mkimg.c), written from the contract, not from the sources ----
 * 저장장치와 이미지(mkimg.c). 소스와 독립적으로 규약에 따라 작성했다. */
uint32_t le32(const uint8_t *p);
void     put32(uint8_t *p, uint32_t v);
uint32_t crc(const void *p, uint32_t n);
uint8_t *slot_ptr(uint32_t medium, uint32_t slot);
struct img {
    uint32_t version, size, load, entry, chip, board, sig_size;
    int confirmed, trial, tried;        /* state record; tried = number of tried words set, from the first on
                                         * 상태 기록. tried는 처음부터 설정된 시도 표시 워드의 수다. */
};
struct img good_image(uint32_t version);                /* accepted by the BL1 under test, no state word set
                                                         * 테스트 중인 BL1이 받아들이며 설정된 상태 워드가 없다. */
void put_image(uint32_t medium, uint32_t slot, const struct img *im);
void put_trial_pair(uint32_t medium, uint32_t slot, int tried);         /* version 2 on trial in slot, version 1 confirmed
     * 해당 slot에서 버전 2는 시험 중이고 버전 1은 확정되었다. */
void put_confirmed_pair(uint32_t medium);               /* version 5 in slot 3, version 4 in slot 4: slot 3 has to start
                                                         * slot 3에 버전 5, slot 4에 버전 4가 있다. slot 3이 시작되어야 한다. */
void set_state(uint8_t *slot, int confirmed, int trial, int tried);     /* state record bound to the slot's header
     * slot 헤더에 연결된 상태 기록 */
void reseal(uint8_t *slot);             /* new header CRC after a change of the header / 헤더를 변경한 뒤의 새 헤더 CRC */
uint32_t tried_words(uint32_t medium, uint32_t slot);
void erase_slot(uint32_t medium, uint32_t slot);        /* head of the slot 0xFF / slot의 시작 부분을 0xFF로 채운다. */
extern uint32_t storage_medium;         /* medium of the last access of BL1 / BL1이 마지막으로 접근한 매체 */
/* The device models reach the storage through these. A read has to lie in slot 3 or 4. One more block is allowed, on the NOR and
 * directly after the header block of a slot: the one 0x80000 away from it, where a flash that is smaller than the slots shows the
 * same header again. It is no event: nothing of a slot is read. A write changes one tried word and nothing else.
 * 장치 모델은 이 함수들로 저장장치에 접근한다. 읽기는 slot 3 또는 4 안에 있어야 한다. NOR에서 slot의 헤더 블록을 읽은 직후에는
 * 블록 하나를 더 허용한다. 해당 블록에서 0x80000만큼 떨어진 곳으로, slot보다 작은 플래시는 같은 헤더를 다시 보여 준다.
 * slot에서 읽는 것이 아니므로 이벤트로 세지 않는다. 쓰기는 시도 표시 워드 하나만 바꾼다. */
const uint8_t *storage_read(uint32_t medium, uint32_t area, uint32_t off);
uint8_t *storage_write(uint32_t medium, uint32_t area, uint32_t off, const uint8_t *data, uint32_t len);
uint32_t storage_offset(uint32_t medium, uint32_t slot);                /* place of a slot inside its medium
     * 매체 안에서 slot의 위치 */
void storage_save(uint32_t medium);     /* for storage_changed(): bytes of slot offsets [from, to) that changed since
                                         * storage_changed()용으로 그때부터 변경된 slot 오프셋 [from, to)의 바이트 */
uint32_t storage_changed(uint32_t medium, uint32_t slot, uint32_t from, uint32_t to, uint32_t *outside);

/* ---- eMMC device (model_emmc.c) behind one of the hosts (model_dw.c, model_sdhci.c) ----
 * 호스트(model_dw.c, model_sdhci.c) 중 하나에 연결된 eMMC 장치(model_emmc.c) */
enum { CUT_NONE, CUT_BEFORE, CUT_GARBAGE, CUT_OLD, CUT_NEW, CUT_AFTER };
enum { ST_IDLE, ST_READY, ST_IDENT, ST_STBY, ST_TRAN, ST_DATA, ST_RCV, ST_PRG };
#define FOR_EVER 0xFFFFFFFFu
struct emmc_knobs {
    int absent;
    uint32_t ready_after;               /* CMD1 answers "busy" so many times / CMD1이 이 횟수만큼 "사용 중"으로 응답한다. */
    uint32_t silent_first;              /* the first commands of all get no answer: the supply still rises
                                         * 전원 전압이 아직 올라가는 중이라 맨 처음 명령들은 응답을 받지 못한다. */
    int by_byte;                        /* byte addressing instead of sectors / 섹터 대신 바이트 주소를 쓴다. */
    int says_other;                     /* CMD1 always names the wrong kind of address: "byte" for sectors and the reverse
                                         * CMD1이 항상 주소 종류를 반대로 알려 섹터 주소를 바이트로, 바이트 주소를 섹터로
                                         * 표시한다 */
    uint32_t blocks;                    /* a smaller device: every area ends after so many; 0 = the size of its array
                                         * 작은 장치에서는 이 블록 수에서 각 영역이 끝난다. 0이면 해당 배열 크기까지다. */
    int no_cmd23;                       /* CMD23 is refused: 1 no answer, 2 an answer with OUT_OF_RANGE, 3 with ERROR
                                         * CMD23을 거부한다. 1은 응답 없음, 2는 OUT_OF_RANGE 응답, 3은 ERROR 응답이다. */
    int misalign_ok;                    /* by_byte, and it delivers a block at an address that is no multiple of 512
                                         * by_byte인데도 512의 배수가 아닌 주소에서 블록을 보낸다. */
    uint32_t bit30_lost_at;             /* the n-th "ready" answer to CMD1, which has no CRC, arrives without bit 30
                                         * CRC가 없는 CMD1의 n번째 "준비됨" 응답에서 비트 30이 빠진다. */
    int dat0_stuck;                     /* DAT0 stays low for ever, CMD0 or not
                                         * CMD0을 보내도 보내지 않아도 DAT0이 계속 저레벨이다. */
    uint32_t host_dead;                 /* from the n-th command of a start on the controller has no clock: registers read as 0
                                         * 시작 후 n번째 명령부터 컨트롤러에 클록이 없어 레지스터가 0으로 읽힌다. */
                                        /* and take nothing; 1 = always
                                         * 쓰기도 받아들이지 않는다. 1이면 항상 그렇다. */
    uint32_t lost_at;                   /* the n-th command of a start gets no answer, / 시작 후 n번째 명령에 응답이 없다. */
    int lost_done;                      /* 0: the device did not see it, 1: it executed it and the answer was lost
                                         * 0이면 장치가 명령을 못 봤고 1이면 실행했지만 응답이 사라졌다. */
    uint32_t mute;                      /* the device executes this command (its index), but the answer never arrives
                                         * 장치가 이 인덱스의 명령을 실행하지만 응답은 오지 않는다. */
    uint32_t hle_at;                    /* DW only: the host does not take the n-th command (HLE)
                                         * DW 전용. 호스트가 n번째 명령을 받아들이지 않는다(HLE). */
    uint32_t bad_read_at, bad_reads;    /* the block reads from the n-th on fail, so many of them
                                         * n번째부터 이 횟수만큼 블록 읽기가 실패한다. */
    int bad_read_kind;                  /* 0: wrong data CRC, 1: no data come, 2: start bit missing, 3: end bit wrong
                                         * 0은 데이터 CRC 오류, 1은 데이터 없음, 2는 시작 비트 누락, 3은 끝 비트 오류다. */
    int bad_read_whole;                 /* and yet every bit of the data is right: only the error says not to use them
                                         * 그래도 데이터의 모든 비트는 정확하다. 이 데이터를 사용하면 안 된다는 신호는
                                         * 오류뿐이다. */
    uint32_t bad_answer_at;             /* the device executes the n-th command and the host reports its answer as damaged,
                                         * 장치가 n번째 명령을 실행하고 호스트가 그 응답의 손상을 보고한다. */
    int bad_answer_kind;                /* 0: CRC (only a command whose answer has one), 1: end bit
                                         * 0은 CRC 오류(응답에 CRC가 있는 명령만), 1은 끝 비트 오류다. */
    uint32_t switch_error_at;           /* the n-th CMD6 changes nothing and sets SWITCH_ERROR; FOR_EVER = every one
                                         * n번째 CMD6이 아무것도 바꾸지 않고 SWITCH_ERROR를 설정한다. FOR_EVER면 매번 그렇다. */
    uint32_t protect;                   /* slot whose state block is write protected / 상태 블록이 쓰기 금지된 slot */
    int protect_rcv;                    /* a refused block leaves the device in the receive state
                                         * 블록이 거부되면 장치가 수신 상태에 남는다. */
    uint32_t refuse;                    /* so many blocks get a negative CRC status
                                         * 이 개수만큼의 블록이 CRC 실패 상태를 받는다. */
    int drop_writes;                    /* a write is acknowledged and not stored
                                         * 쓰기에 성공 응답을 보내지만 저장하지 않는다. */
    uint32_t write_ms;                  /* time to program a block; 0 = well below 1 ms, FOR_EVER = it never ends
                                         * 블록 하나를 프로그램하는 시간이다. 0이면 1 ms보다 훨씬 짧고 FOR_EVER면 끝나지
                                         * 않는다. */
    int cut;                            /* CUT_*: power cut at the first write
                                         * CUT_*는 첫 쓰기에서 전원이 끊기는 경우를 나타낸다. */
};
extern struct emmc_knobs emmc_k;
/* Of this start. inits = controller set-ups (calls of the clock hook), bad_answers = how often bad_answer_at acted, wait_until =
 * no command before this time: the supply rises after a set-up.
 * 이번 시작의 기록이다. inits는 컨트롤러 설정 횟수(클록 훅 호출 수), bad_answers는 bad_answer_at이 동작한 횟수다. 설정 뒤 전원
 * 전압이 올라가므로 wait_until 시각 전에는 명령을 보내지 않는다. */
struct emmc_seen {
    uint32_t cmds, last, reads, writes, inits, bad_answers, switches, ready, idx[64];
    double wait_until;
    uint32_t asked;                     /* CMD17 that the device got, in whatever state; a test may set it to 0
                                         * 장치가 상태와 무관하게 받은 CMD17 수다. 테스트에서 0으로 설정할 수 있다. */
    struct { uint32_t area, arg; int data; } ask[16];   /* the first of them: the area selected, and whether data followed
                                                         * 그중 앞부분의 선택된 영역과 데이터가 이어졌는지 여부 */
};
extern struct emmc_seen emmc_seen;
extern const int emmc_host_is_dw;
void emmc_power_on(void);
void emmc_leave(int state, uint32_t area, uint32_t busy);       /* what a warm reset cut off: state, area, clocks of busy
                                                                 * 웜 리셋이 중단한 작업의 상태, 영역, 사용 중 클록 수 */
int  emmc_state(void);
void emmc_set_up(void);                 /* a host: the clock hook of the chip ran / 호스트에서 칩의 클록 훅이 실행되었다. */
#define EMMC_SLOW    1u                 /* the card clock runs with the divider for identification
                                         * 카드 클록이 식별용 분주값으로 동작한다. */
#define EMMC_74CLK   2u                 /* the device got 74 clocks before this command
                                         * 장치가 이 명령 전에 클록 74회를 받았다. */
#define EMMC_FAST    4u                 /* the card clock runs with the divider for the transfer
                                         * 카드 클록이 전송용 분주값으로 동작한다. */
int  emmc_cmd(uint32_t idx, uint32_t arg, uint32_t *resp, uint32_t flags);      /* 1 = an answer / 1이면 응답이 있다. */
int  emmc_block_out(uint8_t *dst);      /* data of CMD17: 0 good, else 1 + bad_read_kind; 2 = nothing comes
                                         * CMD17의 데이터. 0이면 정상이고 그 외에는 1 + bad_read_kind다. 2이면 아무것도 오지
                                         * 않는다. */
int  emmc_block_in(const uint8_t *src); /* data of CMD24 / 25: 1 = positive CRC status
                                         * CMD24 / 25의 데이터. 1이면 CRC 상태가 정상이다. */
void emmc_clock(void);                  /* a few card clocks / 카드 클록 몇 회 */
int  emmc_dat0_low(void);
int  emmc_host_dead(void);              /* the knob host_dead acts / host_dead 설정이 적용된다. */
int  emmc_bad_answer(int has_crc);      /* a host asks after each answer: 1 = report it as damaged
                                         * 호스트가 응답마다 확인한다. 1이면 응답이 손상되었다고 보고한다. */
void host_model_start(void);            /* the controller as the ROM left it: clock on, odd set-up, old bits set
                                         * ROM이 남긴 컨트롤러 상태다. 클록이 켜져 있고 설정이 특이하며 이전 비트가 남아 있다. */
uint32_t host_model_rd(uint32_t off, uint32_t size);
void host_model_wr(uint32_t off, uint32_t size, uint32_t v);

/* ---- SPI NOR and its controller (model_nor.c) ----
 * SPI NOR와 컨트롤러(model_nor.c) */
struct nor_knobs {
    uint32_t size;                      /* a smaller part, which repeats its contents; 0 = 1 MiB
                                         * 내용이 반복되어 보이는 작은 부품이다. 0이면 1 MiB다. */
    int absent;
    uint32_t protect;                   /* slot in which programs are ignored / 프로그램 명령을 무시하는 slot */
    int one_program;                    /* a unit whose program was cut takes no second one
                                         * 프로그램이 중단된 단위는 두 번째 프로그램을 받아들이지 않는다. */
    int spi_dead;                       /* the controller never finishes a byte; its registers read 1: all ones, 2: 0
                                         * 컨트롤러가 바이트 전송을 끝내지 못한다. 1이면 레지스터의 모든 비트가 1로, 2이면
                                         * 0으로 읽힌다. */
    uint32_t stall_at;                  /* it never finishes the n-th byte of a start, until it is switched off
                                         * 시작 후 n번째 바이트를 끝내지 못하며 전원을 끌 때까지 계속된다. */
    uint32_t bad_block;                 /* the same with the last byte of this block of 512, at every read; 0 = none
                                         * 이 512바이트 블록을 읽을 때마다 마지막 바이트에서 똑같이 멈춘다. 0이면 해당 블록이
                                         * 없다. */
    int deep;                           /* starts in deep power-down / 깊은 절전 상태에서 시작한다. */
    uint32_t busy_ms;                   /* starts with an erase running; FOR_EVER is possible
                                         * 지우기가 진행 중인 상태로 시작한다. FOR_EVER도 가능하다. */
    int prog_busy;                      /* a program never ends / 프로그램이 끝나지 않는다. */
    int cut;                            /* CUT_BEFORE, CUT_GARBAGE (the first cut_bits bits are cleared), CUT_AFTER
                                         * CUT_BEFORE, CUT_GARBAGE(첫 cut_bits개 비트가 지워짐), CUT_AFTER 상태 */
    uint32_t cut_bits;
};
extern struct nor_knobs nor_k;
extern uint32_t nor_programs, spi_bytes, spi_programs_at;       /* of this start; the last is the number of the byte 0x06
                                                                 * 이번 시작의 값들이다. 마지막은 0x06 바이트의 순번이다. */
void nor_start(void);
void nor_tool_wrote(uint32_t off, uint32_t len);        /* a provisioning tool erased and wrote this range
                                                         * 프로비저닝 도구가 이 구간을 지우고 썼다. */
uint32_t spi_model_rd(uint32_t off);
void spi_model_wr(uint32_t off, uint32_t v);

/* ---- UART with the sender of the recovery stream (model_uart.c) ----
 * 복구 스트림 송신자가 연결된 UART(model_uart.c) */
struct uart_knobs {
    const uint8_t *file;                /* image file, 0 = nobody sends / 이미지 파일. 0이면 아무도 보내지 않는다. */
    uint32_t len;
    uint32_t first_ms, gap_ms;          /* time before the first byte of a block, and before its 100th
                                         * 블록의 첫 바이트와 100번째 바이트가 오기 전 시간 */
    uint32_t stop_after;                /* silent from this byte of the file on, 0 = never
                                         * 파일의 이 바이트부터 응답이 없다. 0이면 끝까지 응답한다. */
    uint32_t stale;                     /* bytes 0x55 in the receiver that nobody asked for; FOR_EVER = it never runs dry
                                         * 수신기에 요청하지 않은 0x55 바이트가 있다. FOR_EVER면 계속 들어온다. */
};
extern struct uart_knobs uart_k;
extern char uart_out[];                 /* what BL1 sent / BL1이 보낸 내용 */
extern uint32_t uart_out_n, uart_asked; /* its length, and the number of '?' in it / 길이와 포함된 '?' 개수 */
void uart_start(void);
int  uart_sending(void);                /* a byte is on its way out / 한 바이트를 내보내는 중이다. */
uint32_t uart_model_rd(uint32_t off);
void uart_model_wr(uint32_t off, uint32_t v);

/* ---- watchdog and time (model_wdt.c) ----
 * 워치독과 시간(model_wdt.c) */
struct wdt_seen { uint32_t armed_s, calls; };   /* seconds of the last arming (0 = never), calls of kw_wdt_arm()
                                                 * 마지막에 설정한 시간(초, 0이면 설정한 적 없음)과 kw_wdt_arm() 호출 횟수 */
extern struct wdt_seen wdt_seen;
extern uint32_t kicks_seen;             /* calls of kw_wdt_feed(), cleared by a test
                                         * kw_wdt_feed() 호출 횟수. 테스트가 초기화한다. */
void wdt_start(void);
void wdt_access(void);                  /* one register access / 레지스터 접근 한 번 */

/* ---- hooks ----
 * 훅 */
extern uint32_t fixes_ran;              /* bit n: the entry of the fix-up table that starts at ROM version n
                                         * 비트 n은 ROM 버전 n부터 적용되는 수정 표의 항목이다. */
extern uint32_t sig_calls;

/* ---- the tests, one function per line of the test plan ----
 * 테스트 계획 한 줄당 함수 하나 */
void t1_vectors(void);      void t2_selection(void);    void t3_order(void);    void t4_power_cut(void);
void t5_mark_fails(void);   void t6_limits(void);       void t7_info(void);     void t8_fixups(void);
void t9_emmc(void);         void t10_nor(void);         void t11_ram(void);     void t12_stream(void);
void t13_return(void);      void t14_watchdog(void);    void t15_guards(void);   void t16_nothing_through(void);
void t17_lifetime(void);      void t18_devices(void);
#endif
