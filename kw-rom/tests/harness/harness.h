/* Host tests: what the harness offers to the tests. Read this file first, then any test_*.c.
 *
 * The unchanged C files of the ROM run on this computer. Every register access of the ROM reaches host_rd() / host_wr() in
 * bus.c and from there a model of the device; every RAM address reaches an array. A test
 *   1. calls world_new(): empty media, healthy devices, no request, no watchdog;
 *   2. puts images on the media (mkimg.h) and changes the settings below;
 *   3. calls boot(), which runs rom_main() until it jumps, asks for a reset or has gone round start.max_rounds times;
 *   4. looks at the result in `run`.
 *
 * What must hold in every scenario is not repeated in the tests. bus.c checks it after each boot(): the RAM outside
 * the loaded image is untouched (test plan T9), a started image is in RAM byte for byte as on its medium, the
 * information block has a good CRC, the request was consumed before the first access to a device, soc_early_init() was
 * called before it, the eMMC is idle after CMD0, no byte is on its way in the UART, a watchdog never fired. Until
 * soc_emmc_clock_on() was called, the eMMC host is a block without a clock. The models check the drivers in the same way: a
 * write command, a register that is locked, a FIFO read while it is empty and the like are failures of whichever test caused them.
 *
 * Model time counts CPU cycles at the reset clock. Each access takes KW_DT_POLL_CYCLES, the least a turn of a poll loop
 * takes, so a bound of the ROM lasts at least as long as here. CRC and delay add their time in bus.c.
 * 호스트 테스트에서 하네스가 제공하는 기능이다. 이 파일을 먼저 읽고 원하는 test_*.c를 읽으면 된다. ROM의 C 파일은 수정 없이 이
 * 컴퓨터에서 실행한다. ROM의 모든 레지스터 접근은 bus.c의 host_rd() / host_wr()를 거쳐 장치 모델로 가고 모든 RAM 주소는 배열로
 * 연결된다. 테스트는 다음 순서로 진행한다. 1. world_new()를 호출한다. 매체는 비어 있고 장치는 정상이며 요청과 watchdog은 없다.
 * 2. 매체에 이미지를 넣고(mkimg.h) 아래 설정을 변경한다. 3. boot()를 호출한다. 분기하거나 리셋을 요청하거나 start.max_rounds회
 * 순회할 때까지 rom_main()을 실행한다. 4. `run`에서 결과를 확인한다. 모든 시나리오의 공통 조건은 개별 테스트에서 반복하지 않고
 * boot() 뒤에 bus.c가 매번 확인한다. 로드된 이미지 밖의 RAM은 그대로여야 한다(테스트 계획 T9). 시작된 이미지의 RAM 내용은
 * 매체와 바이트 단위로 일치해야 한다. 정보 블록의 CRC가 맞고 첫 장치 접근 전에 요청이 소비되고 soc_early_init()도 호출돼야
 * 한다. eMMC는 CMD0 뒤 유휴 상태이고 UART에 전송 중인 바이트가 없어야 하며 watchdog은 한 번도 발동하지 않아야 한다.
 * soc_emmc_clock_on()이 호출될 때까지 eMMC 호스트에는 클럭이 없다. 모델도 같은 방식으로 드라이버를 검사한다. 쓰기 명령, 잠긴
 * 레지스터 접근, 빈 FIFO 읽기 등이 발생하면 해당 테스트가 실패한다. 모델 시간은 리셋 클럭의 CPU 사이클로 센다. 각 접근은 폴링
 * 루프 한 번의 최소 시간인 KW_DT_POLL_CYCLES가 걸리므로 ROM의 제한 시간은 적어도 여기서만큼 길다. CRC와 지연에 걸리는 시간은
 * bus.c에서 더한다. */
#ifndef HARNESS_H
#define HARNESS_H
#include <kw/rom.h>

/* --- Counting and reporting (main.c) ---
 * 집계와 보고(main.c) */
void t_case(const char *fmt, ...) __attribute__((format(printf, 1, 2)));    /* begins a case: its name for messages
     * 사례를 시작하고 메시지에 쓸 이름을 지정한다 */
void t_fail(const char *fmt, ...) __attribute__((format(printf, 1, 2)));    /* reports a failure of the current case
     * 현재 사례의 실패를 보고한다 */
#define CHECK(cond, ...) do { if (!(cond)) t_fail(__VA_ARGS__); } while (0)
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

/* --- Time ---
 * 시간 */
#define US(n) ((uint64_t)(n) * (KW_DT_RESET_HZ / 1000000u))
#define MS(n) ((uint64_t)(n) * (KW_DT_RESET_HZ / 1000u))
#ifdef KW_DT_DW_MSHC_INPUT_HZ
#define HOST_INPUT_HZ KW_DT_DW_MSHC_INPUT_HZ
#elif defined KW_DT_DWCMSHC_INPUT_HZ
#define HOST_INPUT_HZ KW_DT_DWCMSHC_INPUT_HZ
#else
#define HOST_INPUT_HZ 0
#endif
#define CARD_INPUT_HZ (HOST_INPUT_HZ ? HOST_INPUT_HZ : KW_DT_RESET_HZ)     /* what the dividers of the eMMC host divide
     * eMMC 호스트 분주기에 들어가는 클럭 */
extern uint64_t now;                    /* cycles since the start of this boot() / 이번 boot() 시작 이후의 사이클 수 */
void pass(uint64_t cycles);             /* lets time go by; a watchdog may fire / 시간을 진행시킨다. watchdog이 발동할 수 있다. */

/* --- Media ---
 * 부팅 매체 */
#define BOOT_AREA_SIZE 0x80000u         /* the least contract 3.1 asks for / 규약 3.1에서 요구하는 최솟값 */
#define USER_AREA_SIZE 0x200000u
#define NOR_SIZE       0x100000u
extern uint8_t boot_area[2][BOOT_AREA_SIZE], user_area[USER_AREA_SIZE], nor_mem[NOR_SIZE];
uint8_t *slot_at(uint32_t medium, uint32_t slot);       /* first byte of slot 1..4 on a storage medium: contract 3
                                                         * 저장 매체에서 slot 1..4의 첫 바이트(규약 3) */

/* --- Settings; world_new() sets the defaults given here ---
 * 설정과 world_new()가 지정하는 기본값 */
struct start {                          /* chip, board and what survived the reset / 칩, 보드와 리셋 뒤에도 남은 내용 */
    int      cold;                      /* 1: power-on. 0: warm reset, the eMMC device stays as card.warm says
                                         * 1이면 전원 투입, 0이면 웜 리셋으로 eMMC 장치는 card.warm이 지정한 상태를 유지한다 */
    uint32_t req[3];                    /* RAM at 36..47 before the start; 0xA5A5A5A5
                                         * 시작 전 RAM의 36..47 위치 값은 0xA5A5A5A5 */
    uint32_t reset_reason;              /* 0 / 값은 0 */
    uint32_t media;                     /* board_media(); the order of the board under test
                                         * board_media()의 기본값은 테스트 대상 보드의 순서 */
    uint32_t board;                     /* board_id(); 0 / board_id()의 기본값은 0 */
    int      strap_rounds;              /* the strap is set in the first n rounds; 0
                                         * 처음 n회 순회 동안 스트랩이 설정된다. 기본값은 0이다. */
    int      stream_allowed;            /* 1 / 값 1 */
    int      max_rounds;                /* 1: give up when nothing started in the first round
                                         * 1이면 첫 순회에서 아무것도 시작되지 않을 때 포기한다 */
    uint32_t only_slot;                 /* reads behind the state block are allowed in this slot only; 0 = in every slot.
                                         * But block 2 where the header has a block number that is a multiple of 512 (contract 3.1)
                                         * 상태 블록 뒤는 이 slot에서만 읽을 수 있다. 0이면 모든 slot에서 허용한다. 단, 헤더
                                         * 블록 번호가 512의 배수인 slot의 블록 2는 예외다(규약 3.1). */
};
enum { FAULT_GARBLED = 1, FAULT_LOST, FAULT_BIT31, FAULT_BIT30 };    /* answer damaged; no answer; that bit of the answer
                                         * to CMD1 wrong, which no CRC protects
     * 응답 손상, 무응답 또는 CRC로 보호되지 않는 CMD1 응답의 해당 비트 오류 */
enum { LATE_PRG = 1, LATE_NOT_READY };  /* CMD13 after a switch: still state prg; tran, but READY_FOR_DATA is 0
                                         * 전환 뒤 CMD13에서 여전히 prg 상태이거나 tran 상태이지만 READY_FOR_DATA가 0인 경우 */
enum { BAD_CRC = 1, BAD_SILENT, BAD_SHORT };            /* block with a wrong CRC; no data; stops in the middle
                                                         * CRC가 틀린 블록, 데이터 없음, 도중 중단 */
enum { WARM_IDLE, WARM_WRITING, WARM_SENDING };
struct card {                           /* eMMC device, model_emmc.c / eMMC 장치 모델은 model_emmc.c에 있다 */
    uint32_t blocks;                    /* a smaller device: every area ends after so many; 0 = the size of its array
                                         * 작은 장치에서는 이 블록 수에서 각 영역이 끝난다. 0이면 해당 배열 크기까지다. */
    int      says_other;                /* CMD1 always names the wrong kind of address: "byte" for sectors and the reverse
                                         * CMD1이 항상 주소 종류를 반대로 알려 섹터 주소를 바이트로, 바이트 주소를 섹터로
                                         * 표시한다 */
    int      absent;                    /* 0 / 값은 0 */
    uint32_t supply_ms;                 /* silent for that long after the supply was switched on; 0
                                         * 전원 투입 뒤 이 시간만큼 응답하지 않는다. 기본값은 0이다. */
    uint32_t cmd1_polls;                /* "not ready" that many times; 2
                                         * 이 횟수만큼 준비되지 않았다고 응답한다. 기본값은 2다. */
    int      byte_addressed;            /* 0 = sector addressing / 0이면 섹터 주소 방식 */
    int      misalign_ok;               /* ... and it delivers a block at an address that is no multiple of 512; 0 = refused
                                         * 512의 배수가 아닌 주소에서도 블록을 전달한다. 0이면 거부한다. */
    uint32_t areas;                     /* boot areas the device has; 2 / 장치의 부팅 영역 수로 기본값은 2 */
    int      warm;                      /* what the device was doing when the SoC was reset; WARM_IDLE
                                         * SoC 리셋 시 장치가 수행하던 동작으로 기본값은 WARM_IDLE */
    uint32_t warm_ms;                   /* WARM_WRITING: still busy for that long
                                         * WARM_WRITING이면 이 시간만큼 계속 busy 상태다 */
    uint32_t fault_at;                  /* the answer to command number n (from 1) of this start is damaged; 0 = never
                                         * 이번 부팅의 n번째 명령(1부터)의 응답을 손상시킨다. 0이면 손상시키지 않는다. */
    int      fault;                     /* FAULT_* / FAULT_* 오류 종류 */
    uint32_t dies_at;                   /* silent for ever from command number n on; 0 = never
                                         * n번째 명령부터 영원히 응답하지 않는다. 0이면 적용하지 않는다. */
    uint32_t mute;                      /* the device executes this command (its index), but the answer is always lost; 0 = none
                                         * 이 인덱스의 명령을 장치가 실행하지만 응답은 매번 사라진다. 0이면 해당 명령이 없다. */
    int      bad;                       /* BAD_*: reads of one block fail ... / BAD_*는 특정 블록의 읽기 오류다 */
    uint32_t bad_area, bad_lba, bad_times;      /* ... that often, then it is good again
                                                 * 이 횟수만큼 실패한 뒤 다시 정상으로 돌아온다 */
    uint32_t switch_errors;             /* the first n CMD6 end in SWITCH_ERROR; 0
                                         * 처음 n번의 CMD6는 SWITCH_ERROR로 끝난다. 기본값은 0이다. */
    uint32_t switch_ms;                 /* a CMD6 keeps DAT0 low for that long; 0 = 0.1 ms
                                         * CMD6가 이 시간만큼 DAT0을 낮게 유지한다. 0이면 0.1 ms다. */
    int      late;                      /* LATE_*: DAT0 is high after the first CMD6, but the device is not done; 0
                                         * LATE_*이면 첫 CMD6 뒤 DAT0은 높지만 장치는 아직 끝나지 않았다. 기본값은 0이다. */
    int      stuck_busy;                /* 1: DAT0 stays low after a CMD6 until CMD0; 2: it is low for ever
                                         * 1이면 CMD6 뒤 CMD0까지 DAT0이 낮고 2이면 계속 낮다 */
};
struct host {                           /* eMMC host of the SoC, model_dw.c or model_sdhci.c
                                         * SoC의 eMMC 호스트로 model_dw.c 또는 model_sdhci.c에 있다 */
    int      unclocked;                 /* the block has no clock: it reads 0 and forgets what is written
                                         * 블록에 클럭이 없어 읽으면 0이고 쓰기는 저장되지 않는다 */
    int      reset_stuck;               /* the controller never ends its reset / 컨트롤러 리셋이 끝나지 않는다 */
    int      clock_stuck;               /* the card clock never starts / 카드 클럭이 시작되지 않는다 */
    int      reset_twice;               /* erratum: only a second reset directly after the first one works
                                         * 정오표에 따라 첫 리셋 직후 두 번째 리셋을 해야 동작한다 */
    uint32_t hle_at;                    /* DW MSHC: command number n meets a hardware-locked error; 0 = never
                                         * DW MSHC에서 n번째 명령에 하드웨어 잠금 오류가 난다. 0이면 발생하지 않는다. */
    uint32_t fifo_depth;                /* DW MSHC: words; 32 / DW MSHC에서 워드 단위이며 기본값은 32다 */
    int      card_detect_open;          /* DWC_mshc: the SoC did not tie the card detect input
                                         * DWC_mshc에서 SoC가 카드 감지 입력을 고정하지 않았다 */
    int      glue;                      /* DWC_mshc: soc_emmc_glue() forces "card present"
                                         * DWC_mshc의 soc_emmc_glue()가 카드 장착 상태를 강제로 지정한다 */
};
struct nor {                            /* SPI NOR and its controller, model_nor.c / SPI NOR와 컨트롤러는 model_nor.c에 있다 */
    uint32_t size;                      /* a smaller part, which repeats its contents; 0 = NOR_SIZE
                                         * 더 작은 부품이라 내용이 반복된다. 0이면 NOR_SIZE다. */
    int      absent;                    /* reads 0xFF / 읽으면 0xFF */
    uint32_t busy_polls;                /* busy for that many status reads; 0
                                         * 이 횟수만큼 상태를 읽는 동안 busy다. 기본값은 0이다. */
    int      addr4;                     /* 4-byte address mode until a reset / 리셋 전까지 4바이트 주소 모드 */
    int      asleep;                    /* deep power-down until 0xAB / 0xAB 전까지 깊은 절전 상태 */
    int      spi_dead;                  /* SPI_*: the controller never finishes a byte; 0
                                         * SPI_*이면 컨트롤러가 한 바이트도 완료하지 못한다. 기본값은 0이다. */
    uint32_t spi_stops_at;              /* it finishes none from byte number n of this start on; 0 = never
                                         * 이번 부팅의 n번째 바이트부터 하나도 완료하지 못한다. 0이면 적용하지 않는다. */
    uint32_t spi_loses;                 /* it does not finish byte number n of this start, but those after it; 0 = none
                                         * 이번 부팅에서 n번째 바이트만 완료하지 못하고 이후 바이트는 완료한다. 0이면 누락이
                                         * 없다. */
    uint32_t bad_block;                 /* every read of this block of 512 bytes ends before its last byte; 0 = none
                                         * 이 512바이트 블록은 읽을 때마다 마지막 바이트 직전에 전송이 끝난다. 0이면 해당
                                         * 블록이 없다. */
};
enum { SPI_READS_FF = 1, SPI_READS_0 }; /* what every register of a dead controller shows: 0 = no clock
                                         * 멈춘 컨트롤러의 모든 레지스터에서 읽는 값이다. 0이면 클럭이 없다. */
struct uart {                           /* sender of the recovery stream and the UART, model_uart.c
                                         * 복구 스트림의 송신자와 UART는 model_uart.c에 있다 */
    const uint8_t *file;                /* what it sends, 512 bytes for each '?'; 0 = nobody there
                                         * '?'마다 512바이트씩 보낼 내용이다. 0이면 송신자가 없다. */
    uint32_t len;
    uint32_t gap_at, gap_ms;            /* one pause before byte gap_at of the file; 0 ms
                                         * 파일의 gap_at번째 바이트 앞에서 한 번 멈춘다. 기본값은 0 ms다. */
    int      stale;                     /* a byte of an older transfer still waits in the receiver
                                         * 이전 전송의 한 바이트가 수신기에 아직 남아 있다 */
    int      tx_dead;                   /* the transmitter never gets ready / 송신기가 끝내 준비되지 않는다 */
};
enum { WDT_ABSENT, WDT_ARMABLE, WDT_FROM_RESET };
struct wdt {                            /* watchdog of the chip, model_wdt.c / 칩의 watchdog은 model_wdt.c에 있다 */
    int      kind;                      /* WDT_ABSENT / 기본값 WDT_ABSENT */
    uint32_t period_ms;                 /* WDT_FROM_RESET: 50 / WDT_FROM_RESET의 기본값은 50 */
};
extern struct start start;
extern struct card card;
extern struct host host;
extern struct nor nor;
extern struct uart uart;
extern struct wdt wdt, wdt_default;     /* wdt_default: what world_new() puts into wdt
                                         * wdt_default는 world_new()가 wdt에 넣는 값이다 */
void world_new(void);

/* --- Result of the last boot() ---
 * 마지막 boot() 결과 */
enum outcome { STARTED = 1, GAVE_UP, RESET_ASKED, STOPPED, RETURNED };      /* STOPPED: by the harness, after a failure
     * STOPPED이면 실패 후 하네스가 중단했다 */
struct run {
    enum outcome outcome;
    uint32_t table;                     /* argument of rom_jump() / rom_jump()의 인자 */
    uint32_t rounds;                    /* rounds that started nothing / 아무것도 시작하지 못한 순회 횟수 */
    uint64_t time;                      /* cycles until the end / 끝날 때까지의 사이클 수 */
    uint32_t medium, slot, how;         /* what started; slot 0 = stream / 시작된 대상이다. slot 0은 스트림이다. */
    uint8_t  reject[5];                 /* [1..4] / 인덱스 [1..4] */
    uint32_t early_inits, clock_ons;    /* calls of soc_early_init() and of soc_emmc_clock_on()
                                         * soc_early_init()과 soc_emmc_clock_on() 호출 횟수 */
    uint32_t arms, arm_s;               /* calls of kw_wdt_arm(), seconds of the last one
                                         * kw_wdt_arm() 호출 횟수와 마지막 호출의 초 단위 시간 */
    char     touched[32];               /* devices in the order of use: E eMMC host, N SPI, U UART; repeats left out
                                         * 사용 순서대로 나열한 장치다. E는 eMMC 호스트, N은 SPI, U는 UART이며 반복은 생략한다. */
    uint64_t touch_time[32];            /* when each of them was reached / 각 장치에 접근한 시점 */
    uint32_t commands;                  /* eMMC commands sent to the device / 장치에 보낸 eMMC 명령 수 */
    uint32_t inits;                     /* how often the device was identified (CMD2) / 장치를 식별한 횟수(CMD2) */
    uint32_t asked;                     /* CMD17 that the device got, in whatever state; a test may set it to 0
                                         * 장치가 상태와 무관하게 받은 CMD17 수다. 테스트에서 0으로 설정할 수 있다. */
    struct { uint32_t area, arg; int data; } ask[16];   /* the first of them: the area selected, and whether data followed
                                                         * 그중 앞부분의 선택된 영역과 데이터가 이어졌는지 여부 */
    uint32_t payload_blocks;            /* blocks behind the first 8 of a slot that were read; not the ROM's question whether a
                                         * NOR repeats its contents
                                         * slot의 첫 8블록 뒤에서 읽은 블록 수다. NOR 내용 반복을 확인하는 ROM의 읽기는
                                         * 제외한다. */
    char     answer[64];                /* what the ROM sent over the UART, 0x3F and others as they are
                                         * ROM이 UART로 보낸 0x3F 등의 값을 그대로 둔다 */
    uint32_t answer_len;
    uint32_t feeds;                     /* calls to the watchdog / watchdog 갱신 횟수 */
    uint64_t kick_gap;                  /* longest time between two services of the watchdog
                                         * watchdog을 연속 두 번 갱신한 사이의 최대 시간 */
};
extern struct run run;
#define SHARED ((struct kw_share *)(void *)data_ram)
extern uint8_t code_ram[KW_DT_CODE_RAM_SIZE], data_ram[KW_DT_DATA_RAM_SIZE];
extern uint32_t ram_checked;            /* scenarios whose RAM was compared (T9) / RAM 내용을 대조한 시나리오 수(T9) */
enum outcome boot(void);
enum outcome boot_fault(void);          /* the same with rom_fault(), without the checks of boot()
                                         * boot()의 검사 없이 rom_fault()로 같은 작업을 한다 */

enum outcome boot_part(void (*part)(void));     /* the same with a function of the test, which calls functions of the ROM
                                                 * ROM 함수를 호출하는 테스트 함수로 같은 작업을 한다 */
uint32_t device_accesses(void);         /* register accesses since the start: "refused" means that this number stays
                                         * 시작 이후의 레지스터 접근 횟수다. 거부됐다는 것은 이 수가 바뀌지 않았다는 뜻이다. */

/* The judge of the media. The models ask it at every read of a block with the place that the device was told. A place outside of
 * the four slots, or outside of start.only_slot, is a forbidden access: a failure that ends the start and is counted by
 * itself, so that a test of the guards can tell it from a wrong reject code (tests/tools/test_guard_mutants.py). One more block
 * is allowed, on the NOR, directly after the header block of a slot: the one 0x80000 away from it, where a chip that is smaller
 * than the slots shows the same header again.
 * 매체 접근을 판정한다. 모델은 블록을 읽을 때마다 장치에 전달된 위치를 이 함수에 넘긴다. 네 slot의 범위 밖이나 start.only_slot
 * 밖이면 금지된 접근이다. 이때 부팅을 중단하고 별도로 집계해 보호 검사 테스트에서 잘못된 거부 코드와 구별할 수 있게
 * 한다(tests/tools/test_guard_mutants.py). NOR에서 slot 헤더 블록을 읽은 직후에는 한 블록을 더 허용한다. 헤더에서 0x80000만큼
 * 떨어진 블록으로 slot보다 작은 칩에서는 같은 헤더가 다시 나타나는 곳이다. */
void     judge_read(uint32_t medium, uint32_t area, uint32_t off);
void     forbidden(const char *what, uint32_t a, uint32_t b) __attribute__((noreturn));
extern uint32_t forbidden_accesses;

/* --- Shorthands of the tests ---
 * 테스트용 단축 함수 */
void request(uint32_t cmd);             /* a valid request in RAM / RAM에 있는 유효한 요청 */
/* The image of that slot of that medium started, with that `how` and after that many rounds.
 * 해당 매체와 slot의 이미지가 지정한 횟수만큼 순회한 뒤 해당 `how` 방식으로 시작됐다. */
void expect_start(uint32_t medium, uint32_t slot, uint32_t how, uint32_t rounds);
void expect_reject(uint32_t slot, uint32_t code);

/* --- Models: called by bus.c ---
 * bus.c가 호출하는 모델 */
void     card_reset(void);              /* a reset of the SoC, or power-on / SoC 리셋 또는 전원 투입 */
void     card_end(void);                /* checks at the jump / 분기 시점의 검사 */
void     emmc_model_reset(void);
uint32_t emmc_rd(uint32_t off, uint32_t size);
void     emmc_wr(uint32_t off, uint32_t size, uint32_t v);
void     nor_model_reset(void);
uint32_t spi_rd(uint32_t off, uint32_t size);
void     spi_wr(uint32_t off, uint32_t size, uint32_t v);
void     nor_end(void);
void     uart_model_reset(void);
uint32_t uart_rd(uint32_t off, uint32_t size);
void     uart_wr(uint32_t off, uint32_t size, uint32_t v);
void     uart_end(void);                /* checks at the jump / 분기 시점의 검사 */
void     wdt_reset(void);
void     wdt_time(void);                /* time went by / 시간이 경과했다 */
void     wdt_service(void);
int      wdt_running(void);

/* --- eMMC device as the two host models see it (model_emmc.c) ---
 * 두 호스트 모델에서 보는 eMMC 장치(model_emmc.c) */
enum { ANSWERED, NO_ANSWER_DUE, SILENT, GARBLED };
void     card_supply(int on);
void     card_clock(uint32_t hz);       /* 0 = stopped / 0이면 정지 상태 */
int      card_command(uint32_t idx, uint32_t arg, uint32_t *resp);
int      card_dat0_low(void);
void     card_missed(void);             /* the host dropped a command: the ROM must begin again with CMD0
                                         * 호스트가 명령을 누락해 ROM이 CMD0부터 다시 시작해야 한다 */
const uint8_t *card_block(void);        /* 512 bytes of the CMD17 just answered / 방금 응답한 CMD17의 512바이트 */
int      card_block_bad(void);          /* BAD_* of this block, 0 = good / 이 블록의 BAD_* 값이다. 0이면 정상이다. */
void     card_block_sent(void);
#endif
