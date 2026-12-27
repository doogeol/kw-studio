/* Behavioural model of the Synopsys DesignWare Mobile Storage Host Controller ("DW MSHC", releases 2.10a and 2.70a) with one
 * eMMC device behind it. It follows the databook text as the published manuals of several chips repeat it, not the driver.
 *
 * Where those texts leave something open the model takes the reading that is harder for a driver, and says so with [A]:
 *   - the error bit of a response is visible before Command Done
 *   - TXDR follows the level of the FIFO during the whole write, also behind the last word and while the device is busy
 *   - a clock command with wait_prvdata_complete is not taken while the device holds DAT0 low
 *   - Data Transfer Over does not come behind a data error (a switch)
 *   - after a transfer that was broken off the internal DMA needs BMOD.SWR or the reset of the controller, not only DMA_RESET
 *
 * Not modelled: boot mode, auto-stop, SDIO, CE-ATA, UHS, the card threshold registers, 64-bit descriptors, card detection.
 * eMMC 장치 하나를 연결한 Synopsys DesignWare Mobile Storage Host Controller("DW MSHC", 버전 2.10a와 2.70a)의 동작 모델이다.
 * 여러 칩의 공개 설명서에 공통으로 실린 데이터북 내용을 기준으로 삼고 드라이버 구현에 의존하지 않는다. 설명이 모호한 부분은
 * 드라이버에 더 까다로운 쪽으로 해석하고 [A]로 표시한다. 응답의 오류 비트가 Command Done보다 먼저 보인다. TXDR은 쓰기 전체
 * 구간에서 FIFO 레벨을 따른다. 마지막 워드를 쓴 뒤와 장치가 사용 중일 때도 마찬가지다. 장치가 DAT0을 Low로 유지하면
 * wait_prvdata_complete가 설정된 클록 명령을 받지 않는다. 데이터 오류 뒤에는 Data Transfer Over가 오지 않는다(옵션으로 변경
 * 가능). 전송이 중단되면 내부 DMA는 DMA_RESET만으로 복구되지 않으며 BMOD.SWR 또는 컨트롤러 리셋이 필요하다. 부팅 모드, 자동
 * 정지, SDIO, CE-ATA, UHS, 카드 임계값 레지스터, 64비트 디스크립터, 카드 감지는 모델링하지 않는다. */
#ifndef DW_MSHC_MODEL_H
#define DW_MSHC_MODEL_H

#include "emmc_card_model.h"
#include "kw_regfile.h"

#define DW_MODEL_REGS       27u
#define DW_MODEL_FIFO_MAX   4096u
#define DW_MODEL_LOG        128u

/* Bits of `options`, and of cfg->param[4].
 * options와 cfg->param[4]의 비트 */
#define DW_MODEL_TXDR_NEEDED    0x01u   /* TXDR only while words are missing, instead of the plain level
                                         * 단순히 FIFO 레벨을 따르지 않고 워드가 더 필요할 때만 TXDR을 발생시킨다. */
#define DW_MODEL_DTO_ON_ERROR   0x02u   /* Data Transfer Over comes behind a data error, too
                                         * 데이터 오류 뒤에도 Data Transfer Over가 온다. */
#define DW_MODEL_HLE_STICKY     0x04u   /* the start bit goes on reading 1 when a command was dropped with HLE
                                         * HLE로 명령이 버려지면 시작 비트가 계속 1로 읽힌다. */
#define DW_MODEL_IDMAC64        0x08u   /* HCON[27]: the internal DMA is the one with 64-bit addresses
                                         * HCON[27]은 내부 DMA가 64비트 주소를 쓴다는 뜻이다. */
#define DW_MODEL_RESP_LATE_OFF  0x10u   /* the error bit of a response and Command Done come together
                                         * 응답의 오류 비트와 Command Done이 함께 온다. */
#define DW_MODEL_FBE_IDLE       0x20u   /* a bus error at the last block of a read, in a FIFO that holds a whole block, leaves
                                         * the data path idle, and nothing in RINTSTS tells of it [A]
                                         * 블록 하나가 통째로 들어가는 FIFO에서 읽기의 마지막 블록에 버스 오류가 나면 데이터
                                         * 경로가 유휴 상태가 되고 RINTSTS에는 아무 표시도 남지 않는다 [A]. */

struct dw_mshc_model {
    /* ---- what a test may change at any time ----
     * 테스트가 언제든 바꿀 수 있는 항목 */
    uint32_t verid, data_width, fifo_depth;     /* VERID, HCON[9:7], words; the last one before the first transfer
                                                 * VERID, HCON[9:7], 워드 수다. 마지막 항목은 첫 전송 전에 바꾼다. */
    uint32_t options;                           /* DW_MODEL_* / DW_MODEL_* 옵션 */
    uint32_t cclk_in;                           /* Hz / Hz 단위 */
    uint32_t start_us, cmd_us, block_us;        /* until the start bit clears, a command ends, a block begins
                                                 * 시작 비트가 지워질 때까지, 명령이 끝날 때까지, 블록이 시작될 때까지의 시간 */
    struct {
        uint32_t drop_after, drops;     /* behind `drop_after` commands, the next `drops` are dropped with HLE
                                         * 명령 drop_after개를 처리한 뒤 다음 drops개를 HLE로 버린다. */
        uint32_t clk_drop_after, clk_drops;     /* the same for clock commands / 클록 명령에도 같은 방식으로 적용한다. */
        uint32_t stuck;                 /* so many of the next start bits never clear, clock commands included
                                         * 클록 명령을 포함해 다음 시작 비트 중 이 개수만큼은 끝내 지워지지 않는다. */
        uint32_t stuck_resets;          /* so many of the next resets never end / 다음 리셋 중 이 개수만큼은 끝나지 않는다. */
        uint32_t rint;                  /* raised once: by the next command (bits 1, 6, 8), or at data block `rint_block` of the
                                         * next transfer (bits 7, 9, 11, 13, 15), 0 being the first
                                         * 다음 명령(비트 1, 6, 8) 또는 다음 전송의 rint_block번째 데이터 블록(비트 7, 9, 11,
                                         * 13, 15)에서 한 번 발생한다. 첫 블록은 0이다. */
        uint32_t rint_block;
        uint32_t no_start;              /* 1: the data of the next read never starts, and nothing is said about it
                                         * 1이면 다음 읽기의 데이터 단계가 시작되지 않고 아무런 통지도 없다. */
        uint32_t fbe;                   /* 1: the next descriptor fetch ends with a bus error. The internal DMA then does nothing
                                         * until the reset of the controller, CTRL bit 0
                                         * 1이면 다음 디스크립터를 가져올 때 버스 오류가 난다. 내부 DMA는 컨트롤러를 리셋할
                                         * 때까지(CTRL 비트 0) 아무 일도 하지 않는다. */
        uint32_t no_own;                /* 1: the internal DMA finds the next descriptor without OWN
                                         * 1이면 내부 DMA가 다음 디스크립터에서 OWN이 꺼져 있음을 확인한다. */
    } fault;
    /* ---- what a test may look at ----
     * 테스트가 확인할 수 있는 항목 */
    uint32_t cmds[DW_MODEL_LOG], ncmds;         /* command words that reached the card interface, oldest first
                                                 * 카드 인터페이스에 도달한 명령 워드를 오래된 순서로 기록한다. */
    uint32_t clk_cmds;                          /* clock commands that took effect / 적용된 클록 명령 */
    uint32_t issued;                            /* writes of the start bit / 시작 비트를 쓴 횟수 */
    uint32_t resets, fifo_resets, dma_resets;   /* writes of the bits of CTRL / CTRL 비트에 쓴 횟수 */
    uint32_t htos, clock_stops;                 /* HTO; stalls of a transfer by a full or empty FIFO
                                                 * HTO와 FIFO가 차거나 비어서 전송이 멈춘 횟수 */
    uint32_t des0[16], des1[16], ndesc;         /* descriptors of the last transfer / 마지막 전송의 디스크립터 */
    uint32_t dma_blocks, pio_words;
    /* ---- private ----
     * 내부 상태 */
    const struct kw_sim_env *env;
    struct emmc_card *card;
    struct kw_regfile regs;
    uint32_t val[DW_MODEL_REGS];
    uint32_t irq;
    uint32_t rint, idsts, resp[4];
    uint64_t reset_until;
    uint32_t sh_div, sh_ena;            /* the clock registers as the card clock domain has them
                                         * 카드 클록 도메인에서 보는 클록 레지스터 */
    uint8_t  pending, sticky, stuck, dropped;   /* a start waits to be taken; the start bit reads 1 for another reason
                                                 * 시작 요청이 수락을 기다리는 상태와 다른 이유로 시작 비트가 1로 읽히는 상태 */
    uint64_t take_at;
    uint8_t  running;                   /* command on the wire: 1 before the early error bit, 2 before Command Done
                                         * 전송 중인 명령이다. 1은 앞선 오류 비트가 보이기 전이고 2는 Command Done 전이다. */
    uint64_t cmd_at;
    uint32_t cmd, early, late;          /* command word; RINTSTS bits of both moments / 명령 워드와 두 시점 각각의 RINTSTS 비트 */
    uint8_t  data;                      /* the data path: 0 idle, 1 read, 2 write, 3 hangs behind an error, 4 the DMA has died
                                         * 데이터 경로의 상태다. 0은 유휴, 1은 읽기, 2는 쓰기, 3은 오류 뒤 멈춤, 4는 DMA 동작
                                         * 불능이다. */
    uint8_t  fetched, dma, stalled, stopped, crc_bad, sending;
    uint8_t  halted, torn;              /* the internal DMA: behind a bus error; behind a transfer that was broken off
                                         * 내부 DMA의 버스 오류 이후 상태와 전송 중단 이후 상태 */
    uint32_t bytes_left;                /* that the card side has still to move / 카드 쪽에서 더 옮겨야 하는 양 */
    uint32_t host_words;                /* that the host side has still to move / 호스트 쪽에서 더 옮겨야 하는 양 */
    uint32_t block_no, fill;            /* number of the block; words of it that have passed
                                         * 블록 번호와 그 블록에서 이미 통과한 워드 수 */
    uint64_t block_at, moved_at, stall_at;
    uint8_t  block[512];
    uint32_t fifo[DW_MODEL_FIFO_MAX], head, count;
    uint32_t desc, buf, buf_left, des[4];
    uint64_t rst_low_at, rst_high_at;
    uint8_t  ticking;
};

extern const struct kw_sim_model_ops dw_mshc_model_ops;
extern const struct kw_sim_model_desc dw_mshc_model_desc;
/* Power-on state. cfg->irq[0]: the interrupt line. link[0]: the struct emmc_card. param[], each 0 for the default in
 * brackets: [0] cclk_in in Hz (104,000,000); [1] VERID (0x5342270A); [2] HCON data width (1 = 32 bits); [3] FIFO depth in
 * words (32); [4] options (0); [5] to [7] start_us (1), cmd_us (2), block_us (2).
 * 전원을 켠 초기 상태다. cfg->irq[0]은 인터럽트 라인이고 link[0]은 struct emmc_card다. param[]의 각 값이 0이면 괄호 안의
 * 기본값을 쓴다. [0]은 cclk_in 주파수(Hz, 104,000,000), [1]은 VERID(0x5342270A), [2]는 HCON 데이터 폭(1 = 32비트), [3]은 FIFO
 * 깊이(32워드), [4]는 옵션(0)이다. [5]~[7]은 차례대로 start_us(1), cmd_us(2), block_us(2)다. */
void dw_mshc_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* The card clock that reaches the device now, in Hz; 0: stopped.
 * 현재 장치에 도달하는 카드 클록 주파수(Hz)다. 0이면 멈춘 상태다. */
uint32_t dw_mshc_model_hz(const struct dw_mshc_model *m);

#endif /* DW_MSHC_MODEL_H / DW_MSHC_MODEL_H 헤더 가드 */
