/* Behavioural model of the Synopsys DWC_mshc in its SDHCI-compatible mode (host version 4 off), with an eMMC device behind it
 * (emmc_card_model.h). It follows the text of the SD Host Controller standard and of the DWC registers, whatever the driver
 * does, and knows of the device only responses, blocks, CRC results and the level of DAT0.
 *
 * Commands and blocks take the time that they need at the card clock, counted in whole microseconds. The registers are
 * bytes, so every width reaches them; a command is launched by the write of byte 0x0F.
 *
 * Where the standard leaves something open the model takes the reading that is harder for a driver ("strict"):
 *   - an error of a command holds Command Inhibit (CMD) until the reset of the CMD line, an error of the data phase holds
 *     Command Inhibit (DAT) until the reset of the DAT line;
 *   - the levels of DAT3 to DAT0 in the present state are wrong until 40 us after the reset of a line has ended;
 *   - the reset of everything clears the vendor area, too;
 *   - with the status enable of the data time-out off the controller goes on waiting.
 *
 * Not modelled, and a violation when used: SDMA, ADMA3, 64-bit ADMA2, automatic commands, host version 4, tuning, preset values,
 * stop at block gap.
 * SDHCI 호환 모드(호스트 버전 4 꺼짐)의 Synopsys DWC_mshc에 eMMC 장치(emmc_card_model.h)를 연결한 동작 모델이다. 드라이버
 * 구현과 무관하게 SD Host Controller 표준과 DWC 레지스터 설명을 따른다. 장치에서는 응답, 블록, CRC 결과, DAT0 레벨만 본다.
 * 명령과 블록은 카드 클록에서 걸리는 시간만큼 진행하며 정수 마이크로초 단위로 센다. 레지스터가 바이트 단위이므로 모든 폭으로
 * 접근할 수 있다. 바이트 0x0F에 쓰면 명령이 시작된다. 표준이 명확하지 않으면 드라이버에 더 까다로운 해석("strict")을 따른다.
 * 명령 오류가 나면 CMD 라인 리셋까지 Command Inhibit (CMD)가 유지되고 데이터 단계 오류가 나면 DAT 라인 리셋까지 Command
 * Inhibit (DAT)가 유지된다. 라인 리셋 종료 후 40 us가 지나기 전에는 현재 상태의 DAT3~DAT0 레벨이 틀린 값이다. 전체 리셋은
 * 공급업체 전용 영역까지 지운다. 데이터 타임아웃의 상태 활성화 비트가 꺼져 있으면 컨트롤러는 계속 기다린다. SDMA, ADMA3,
 * 64비트 ADMA2, 자동 명령, 호스트 버전 4, 튜닝, 프리셋 값, 블록 간격에서 정지하는 기능은 모델링하지 않으며 사용하면 위반이다. */
#ifndef DWCMSHC_MODEL_H
#define DWCMSHC_MODEL_H

#include "emmc_card_model.h"
#include "kw_sim_model.h"

#define DWCMSHC_MODEL_SIZE 0x1000u      /* bytes of the register block / 레지스터 블록의 바이트 수 */
#define DWCMSHC_MODEL_LOG  128u

/* kw_sim_model_cfg.param[]. dwcmshc_model_defaults() fills in all of them.
 * kw_sim_model_cfg.param[] 항목이다. dwcmshc_model_defaults()가 모두 채운다. */
enum {
    DWCMSHC_P_VERSION,                  /* host controller version: 5 / 호스트 컨트롤러 버전 5 */
    DWCMSHC_P_CAPS,                     /* capabilities, low word. Bit 19: ADMA2 is there
                                         * 기능 정보의 하위 워드다. 비트 19는 ADMA2 지원 여부다. */
    DWCMSHC_P_TMCLK,                    /* clock of the data time-out in Hz: 50 MHz
                                         * 데이터 타임아웃 클록 주파수(Hz)는 50 MHz다. */
    DWCMSHC_P_VENDOR,                   /* offset of the vendor area, which 0xE8 states: 0x500; 0: there is none
                                         * 0xE8에 표시된 공급업체 전용 영역의 오프셋은 0x500이다. 0이면 해당 영역이 없다. */
    DWCMSHC_P_FLAGS,                    /* DWCMSHC_PF_* / DWCMSHC_PF_* 플래그 */
    DWCMSHC_P_STABLE_US,                /* the internal clock needs so long to become stable: 5
                                         * 내부 클록이 안정될 때까지 걸리는 시간은 5다. */
    DWCMSHC_P_CORE_HZ,                  /* base clock of the divider: 200 MHz. See core_hz below
                                         * 분주기 기준 클록은 200 MHz다. 아래 core_hz를 참고한다. */
};
#define DWCMSHC_PF_PIN_OPEN  0x01u      /* the card-detect pin is not tied: "no card" unless the test level replaces it
                                         * 카드 감지 핀이 고정되지 않았다. 테스트 레벨로 대체하지 않으면 카드 없음 상태다. */
#define DWCMSHC_PF_NEED_PLL  0x02u      /* the card clock runs only with PLL Enable
                                         * PLL Enable이 설정된 경우에만 카드 클록이 동작한다. */
#define DWCMSHC_PF_NO_RST    0x04u      /* the vendor area lacks the two bits of the reset pin
                                         * 공급업체 전용 영역에 리셋 핀용 두 비트가 없다. */
#define DWCMSHC_PF_NO_POINTER 0x08u     /* the vendor area is there, but the pointer at 0xE8 reads 0
                                         * 공급업체 전용 영역은 있지만 0xE8의 포인터는 0으로 읽힌다. */

/* Faults, all 0 after the init. A test changes them at any time.
 * 결함 설정은 초기화 직후 모두 0이다. 테스트가 언제든 바꿀 수 있다. */
struct dwcmshc_model_fault {
    uint8_t  reset_stuck;               /* bits of Software Reset that never read 0 again
                                         * 다시는 0으로 읽히지 않는 Software Reset 비트 */
    uint8_t  inhibit_stuck;             /* 1: Command Inhibit (CMD) reads 1 whatever happens
                                         * 1이면 어떤 상황에서도 Command Inhibit (CMD)가 1로 읽힌다. */
    uint8_t  clock_stuck;               /* 1: the internal clock never becomes stable / 1이면 내부 클록이 안정되지 않는다. */
    uint8_t  complete_too;              /* 1: Command Complete comes together with a command time-out
                                         * 1이면 명령 타임아웃과 Command Complete가 함께 온다. */
    uint8_t  tout_too;                  /* 1: Data Timeout Error comes together with Transfer Complete
                                         * 1이면 Data Timeout Error와 Transfer Complete가 함께 온다. */
    uint8_t  lost_xfer;                 /* 1: Transfer Complete never comes / 1이면 Transfer Complete가 오지 않는다. */
    uint16_t force_cmd;                 /* error status bits that end the next data command at its response, then 0
                                         * 다음 데이터 명령을 응답 시점에 끝내는 오류 상태 비트다. 이후에는 0이다. */
    uint16_t force_data;                /* the same at its first block / 첫 블록에서 같은 역할을 한다. */
};

/* One launched command.
 * 시작된 명령 하나 */
struct dwcmshc_model_cmd {
    uint32_t xfer;                      /* transfer mode | command << 16 as in force
                                         * 현재 적용 중인 transfer mode | command << 16 값 */
    uint32_t arg;
    uint32_t sd_hz;                     /* card clock / 카드 클록 */
    uint16_t nie, eie, nsig, esig;      /* enables / 활성화 상태 */
    uint16_t blksz, blkcnt;
};

struct dwcmshc_model {
    struct dwcmshc_model_fault fault;
    /* NULL, or the present rate of the base clock; else param[DWCMSHC_P_CORE_HZ]. The bus asks with its lock held: the
     * function calls other models only.
     * NULL이거나 기준 클록의 현재 주파수를 반환하는 함수다. 함수가 없으면 param[DWCMSHC_P_CORE_HZ]를 쓴다. 버스가 잠금을 잡고
     * 호출하므로 이 함수는 다른 모델만 호출한다. */
    uint32_t (*core_hz)(void *arg);
    /* NULL, or 0 while the clocks of the block are gated: an access is a violation then.
     * NULL이거나 블록의 클록이 차단된 동안 0을 반환한다. 이때 접근하면 위반이다. */
    int (*clocked)(void *arg);
    void *clock_arg;
    struct dwcmshc_model_cmd log[DWCMSHC_MODEL_LOG];    /* the first commands since nlog = 0 / nlog = 0 이후의 첫 명령들 */
    uint32_t nlog;                      /* commands since then / 그 뒤의 명령 수 */
    uint32_t resets[3];                 /* software resets: all, CMD line, DAT line
                                         * 소프트웨어 리셋 횟수다. 전체, CMD 라인, DAT 라인 순이다. */
    uint32_t rst_pulses;                /* pulses on the reset pin of the device / 장치 리셋 핀의 펄스 수 */
    uint32_t dma_blocks, pio_blocks;    /* blocks moved / 옮긴 블록 수 */
    uint32_t vendor_writes;             /* writes into the vendor area / 공급업체 전용 영역에 쓴 횟수 */
    uint32_t desc[8][2];                /* descriptor lines of the last ADMA2 transfer / 마지막 ADMA2 전송의 디스크립터 행 */
    uint32_t ndesc;
    /* ---------------------------------------------------------------------------------------------------------------- */
    const struct kw_sim_env *env;
    struct emmc_card *card;
    uint32_t irq;
    uint32_t param[8];
    uint8_t  reg[DWCMSHC_MODEL_SIZE];   /* what the registers hold; status and present state are kept apart
                                         * 레지스터에 저장한 값이다. 상태와 현재 상태는 따로 관리한다. */
    uint16_t nis, eis;
    uint16_t nis_seen, eis_seen;        /* status bits that the driver has read since they were set
                                         * 설정된 뒤 드라이버가 읽은 상태 비트 */
    uint32_t bus_hz;                    /* what the pins of the card see / 카드 핀에 나타나는 값 */
    uint8_t  bus_width, bus_mode;
    uint8_t  level;                     /* of the interrupt line / 인터럽트 라인의 값 */
    uint8_t  swrst;                     /* reset bits that still read 1, until swrst_at
                                         * swrst_at까지 계속 1로 읽히는 리셋 비트 */
    uint64_t swrst_at, stable_at;
    uint64_t levels_at;                 /* the levels of the data lines are valid from here on
                                         * 이 시점부터 데이터 라인의 레벨이 유효하다. */
    uint64_t rst_low_at, rst_high_at;
    uint8_t  rst_low;
    uint8_t  cstate, dstate;            /* of the CMD line and of the DAT lines, see dwcmshc_model.c
                                         * CMD 라인과 DAT 라인의 상태다. dwcmshc_model.c를 참고한다. */
    uint64_t cmd_at, data_at, deadline, card_now;
    uint16_t cmd, mode;                 /* of the command in flight; mode: of the data phase
                                         * 진행 중인 명령의 값이며 mode는 데이터 단계의 모드다. */
    uint32_t arg;
    uint32_t left;                      /* blocks to go, 0xFFFFFFFF: until an abort
                                         * 남은 블록 수다. 0xFFFFFFFF이면 중단할 때까지 계속한다. */
    uint8_t  buf[512];
    uint32_t pos;                       /* bytes of the buffer that the driver has moved / 드라이버가 옮긴 버퍼의 바이트 수 */
    uint32_t line_addr, line_left, seg_addr;
    uint8_t  line_end;
};

extern const struct kw_sim_model_ops dwcmshc_model_ops;
extern const struct kw_sim_model_desc dwcmshc_model_desc;
/* The usual parameters: version 5, 8 bits, ADMA2, TMCLK 50 MHz, vendor area at 0x500 with the reset pin, base clock 200 MHz.
 * irq and link stay as they are.
 * 일반적인 매개변수는 버전 5, 8비트, ADMA2, TMCLK 50 MHz, 0x500의 리셋 핀이 있는 공급업체 전용 영역, 기준 클록 200 MHz다.
 * irq와 link는 그대로 둔다. */
void dwcmshc_model_defaults(struct kw_sim_model_cfg *cfg);
/* Power-on state. cfg->irq[0]: the interrupt line; param[]: DWCMSHC_P_*; link[0]: the struct emmc_card.
 * 전원을 켠 초기 상태다. cfg->irq[0]은 인터럽트 라인, param[]은 DWCMSHC_P_*, link[0]은 struct emmc_card다. */
void dwcmshc_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* What a register holds at the moment, without the side effects of a read. width: 1, 2 or 4.
 * 읽기에 따른 부수 효과 없이 레지스터의 현재 값을 확인한다. width는 1, 2 또는 4다. */
uint32_t dwcmshc_model_get(const struct dwcmshc_model *m, uint32_t off, uint32_t width);
/* Card clock on the pin in Hz, 0: stopped.
 * 핀에 나오는 카드 클록 주파수(Hz)다. 0이면 멈춘 상태다. */
uint32_t dwcmshc_model_sd_hz(const struct dwcmshc_model *m);

#endif /* DWCMSHC_MODEL_H / DWCMSHC_MODEL_H 헤더 가드 */
