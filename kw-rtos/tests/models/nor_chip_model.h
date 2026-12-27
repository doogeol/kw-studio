/* Behavioural model of SPI NOR flash chips, written from the data sheets and not from the table of the driver.
 *
 * It works clock by clock at the pins: the chip counts the clocks of its own command, so a controller that uses other
 * lines, another number of dummy clocks or a wrong address length gets what the real chip would give, and a violation. A
 * chip decodes only the commands it has. Every one-time bit that is set is counted.
 * 드라이버의 표에 의존하지 않고 데이터시트를 바탕으로 만든 SPI NOR 플래시 칩의 동작 모델이다. 핀에서 한 클록씩 동작하며 칩은
 * 자체 명령의 클록 수를 센다. 컨트롤러가 다른 라인이나 다른 수의 더미 클록, 잘못된 주소 길이를 쓰면 실제 칩처럼 응답하고
 * 위반도 보고한다. 칩마다 지원하는 명령만 디코딩한다. 설정된 일회용 비트를 모두 센다. */
#ifndef NOR_CHIP_MODEL_H
#define NOR_CHIP_MODEL_H

#include "kw_sim_model.h"
#include "spi_slave.h"

/* What tells one part from another: a "personality".
 * 부품마다 다른 고유 특성 */
struct nor_chip_part {
    const char *name;
    uint8_t id[3];
    uint8_t kw_part;        /* KW_NOR_* / KW_NOR_* 값 */
    uint8_t shared;         /* other parts have this ID, and the driver takes another entry without kw,part
                             * 다른 부품도 이 ID를 쓴다. kw,part가 없으면 드라이버는 다른 항목을 선택한다. */
    char maker;             /* W, G, P, M; 0: a chip that no table knows / W, G, P, M 중 하나다. 0이면 어느 표에도 없는 칩이다. */
    uint8_t w31, w11, cr31; /* 31h writes SR2; 11h writes SR3; 31h writes the configuration register instead (P25Q16H)
                             * 31h는 SR2, 11h는 SR3에 쓴다. P25Q16H에서는 31h가 대신 구성 레지스터에 쓴다. */
    uint8_t w01two;         /* 01h takes two bytes / 01h는 두 바이트를 받는다. */
    uint8_t w01clear;       /* bits of SR2 that 01h with one byte clears / 한 바이트짜리 01h 명령으로 지워지는 SR2 비트 */
    uint8_t lb0, nsec, sec0;    /* security registers: first lock bit in SR2, number, chip address of the first >> 12
                                 * 보안 레지스터의 첫 잠금 비트(SR2), 개수, 첫 레지스터의 칩 주소 >> 12 */
    uint16_t secsz;
    uint8_t wps;            /* individual locks behind SR3 bit 2 / SR3 비트 2로 제어하는 개별 잠금 */
    uint8_t fail2;          /* SR2 bit 2 reports a failure / SR2 비트 2가 실패를 나타낸다. */
    uint8_t perm;           /* SR1 bit 7 with SR2 bit 0 locks for ever
                             * SR1 비트 7과 SR2 비트 0을 함께 설정하면 영구 잠금이 된다. */
    uint8_t vol;            /* 50h / 50h 명령 */
    uint8_t page;           /* 81h / 81h 명령 */
    uint8_t uid;            /* bytes of 4Bh / 4Bh 명령의 바이트 수 */
    uint8_t otp, dpb, cr2;  /* Macronix: OTP areas; 68h; configuration register 2
                             * Macronix의 OTP 영역, 68h 명령, 구성 레지스터 2 */
    uint8_t dc;             /* bit that changes the dummy clocks of EBh: 2 SR2 bit 4, 3 SR3 bit 0
                             * EBh의 더미 클록 수를 바꾸는 비트다. 2는 SR2 비트 4, 3은 SR3 비트 0이다. */
    uint8_t mhz, mhz4;      /* highest clock; of the commands with two or four lines
                             * 최대 클록과 두 라인 또는 네 라인을 쓰는 명령의 최대 클록 */
    uint8_t sfdp;           /* answers 5Ah: with the size that the chip has, whatever its ID says
                             * 5Ah에 응답할 때 ID와 관계없이 실제 칩 용량을 알린다. */
    uint8_t log2size;       /* 0: the capacity code of the ID / 0이면 ID의 용량 코드를 사용한다. */
    /* Longest times of the data sheet in milliseconds, page program in microseconds; 0: that sheet has not been read.
     * 데이터시트의 최대 시간이다. 밀리초 단위이며 페이지 프로그램은 마이크로초 단위다. 0이면 해당 데이터시트를 확인하지
     * 않았다. */
    uint16_t max_w, max_pp_us, max_4k, max_64k;
};
extern const struct nor_chip_part nor_chip_parts[];
extern const uint32_t nor_chip_nparts;
/* Index of a part by its name; the program ends if there is none.
 * 이름으로 부품 인덱스를 찾는다. 없으면 프로그램을 끝낸다. */
uint32_t nor_chip_find(const char *name);

struct nor_chip {
    struct spi_slave pins;              /* first: a link of a controller model / 첫 멤버는 컨트롤러 모델의 링크다. */
    const struct kw_sim_env *env;
    const struct nor_chip_part *p;
    uint8_t *mem;
    uint32_t size;

    /* cells that keep their value without power
     * 전원 없이도 값을 유지하는 셀 */
    uint8_t nv[3];                      /* status registers 1 to 3; Macronix: SR, CR, CR2
                                         * 상태 레지스터 1~3이다. Macronix는 SR, CR, CR2다. */
    uint8_t scur;                       /* Macronix security register, its stored bits / Macronix 보안 레지스터에 저장된 비트 */
    uint8_t sec[4][1024];
    uint8_t perm_locked;

    /* volatile
     * 휘발성 상태 */
    uint8_t vv[3];                      /* what the registers show / 레지스터에 표시되는 값 */
    uint8_t lock[16 + 16 + 256];        /* individual locks / 개별 잠금 */
    uint8_t wel, vol_en, otp_mode, reset_en, continuous, fail;
    uint64_t busy_until;
    uint64_t deaf_until;                /* behind the reset pair: the chip answers nothing
                                         * 리셋 명령 쌍 뒤에 칩이 응답하지 않는 시간 */
    uint8_t busy_op;                    /* opcode at work / 진행 중인 명령 코드 */
    uint8_t before[3];                  /* registers before the status write at work / 진행 중인 상태 쓰기 이전의 레지스터 값 */
    uint32_t busy_addr, busy_len;       /* bytes of the array at work / 작업 중인 메모리 배열의 바이트 */

    /* the command on the wire
     * 신호선에서 전송 중인 명령 */
    uint8_t selected, op, decoded, phase;
    uint32_t hz;
    uint32_t nbits, addr, clocks;
    uint32_t shift;
    uint8_t alen, alines, dummy, dlines, dout, mode_byte;
    uint8_t in[260], out, outbits;
    uint32_t nin, nout;

    /* set by the test: times in microseconds, and what goes wrong
     * 테스트가 설정하는 시간(마이크로초)과 발생할 문제 */
    uint32_t t_w, t_pp, t_4k, t_64k, t_chip;
    uint32_t t_rst;                     /* recovery behind the reset pair / 리셋 명령 쌍 뒤의 복구 시간 */
    const uint8_t *sfdp;                /* 64 bytes that 5Ah gives instead of the true table; NULL: the true one
                                         * 5Ah가 실제 표 대신 반환할 64바이트다. NULL이면 실제 표를 반환한다. */
    uint8_t absent;                     /* 1: all ones; 2: all zeros / 1이면 모든 비트가 1이고 2이면 모두 0이다. */
    uint8_t dead_busy;                  /* status 03h for ever / 상태가 계속 03h다. */
    uint8_t no_wel;                     /* ignores 06h / 06h를 무시한다. */
    uint8_t wp_low;                     /* the pin WP# is low / WP# 핀이 Low다. */
    uint8_t fail_next;                  /* the next program or erase fails and says so where the chip can
                                         * 다음 프로그램이나 지우기가 실패하며 칩이 지원하는 경우 실패를 알린다. */
    uint32_t stuck_unit;                /* the individual lock of the unit at this address stays as it is; 0: none
                                         * 이 주소가 속한 단위의 개별 잠금이 그대로 유지된다. 0이면 해당 없음이다. */
    uint32_t misread;                   /* the n-th read of a status register from now gives wrong bits; 0: none
                                         * 지금부터 n번째 상태 레지스터 읽기에 틀린 비트를 반환한다. 0이면 오류가 없다. */
    uint8_t noise[3];                   /* bits of the three registers that read as 1 without being it
                                         * 실제 값과 달리 1로 읽히는 세 레지스터의 비트 */
    uint32_t cut;                       /* power of the CONTROLLER is cut at the n-th clock from now; 0: never
                                         * 지금부터 n번째 클록에서 컨트롤러 전원을 끊는다. 0이면 끊지 않는다. */
    uint32_t cut_work;                  /* ... or directly behind the start of the n-th program, erase or status write; 0: never
                                         * 또는 n번째 프로그램, 지우기, 상태 쓰기를 시작한 직후 전원을 끊는다. 0이면 끊지
                                         * 않는다. */
    uint8_t cut_low;                    /* the chip select stays low then / 이때 칩 선택 라인은 Low로 유지된다. */
    uint8_t cut_busy;                   /* the chip was at work at that moment, however long ago that is on the clock
                                         * 클록상 얼마나 오래전이든 그 시점에 칩이 작업 중이었다. */
    uint8_t dead;                       /* the controller is cut off: nothing reaches the chip until nor_chip_reboot()
                                         * 컨트롤러가 차단돼 nor_chip_reboot() 전에는 아무것도 칩에 도달하지 않는다. */
    uint32_t tear;                      /* status write at work at a power cut: 0 new, 1 old, 2 one register old, 3 garbage
                                         * 전원 차단 시 진행 중이던 상태 쓰기 결과다. 0은 새 값, 1은 이전 값, 2는 한 레지스터만
                                         * 이전 값, 3은 쓰레기 값이다. */
    uint32_t seed;
    uint32_t forbid_lo, forbid_hi;      /* nor_chip_forbid() / nor_chip_forbid() 설정 */
    uint8_t sec_judged, sec_allowed;    /* nor_chip_allow_sec() / nor_chip_allow_sec() 설정 */

    /* counters
     * 카운터 */
    uint32_t one_time_sets, sr_writes, violations, cycles;
    uint32_t torn_array, torn_sr;       /* power cycles that met a program or an erase of the array, a status write at work
                                         * 메모리 배열의 프로그램이나 지우기 또는 상태 쓰기 도중 전원을 껐다 켠 횟수 */
    uint32_t count[256];                /* commands by opcode / 명령 코드별 명령 수 */
    uint32_t writes;                    /* programs, erases and status writes that the chip was told to do, refused ones, too
                                         * 거부된 것까지 포함해 칩에 요청한 프로그램, 지우기, 상태 쓰기 횟수 */
    uint32_t bad_mode_bytes;            /* EBh with a mode byte other than FFh / 모드 바이트가 FFh가 아닌 EBh 명령 */
};
extern const struct kw_sim_model_desc nor_chip_model_desc;
/* A new chip, erased, with power. cfg->param[0]: index into nor_chip_parts[]; param[1] = 1: the array keeps what it holds;
 * cfg->link[0]: its array, 1 << (capacity code) bytes.
 * 지운 상태로 전원이 들어온 새 칩이다. cfg->param[0]은 nor_chip_parts[]의 인덱스다. param[1] = 1이면 배열의 기존 내용을
 * 유지한다. cfg->link[0]은 크기가 1 << (용량 코드)바이트인 배열이다. */
void nor_chip_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
/* Power off and on. What the chip was doing at this moment, or at the moment of the cut before it, is torn.
 * 전원을 껐다 켠다. 지금 또는 그전에 전원이 끊긴 시점에 칩이 진행하던 작업은 일부만 반영된다. */
void nor_chip_power_cycle(struct nor_chip *c);
/* The controller is alive again after a cut; the chip kept its power. If the chip select was held low the cycle goes on.
 * 전원 차단 뒤 컨트롤러가 다시 동작한다. 칩의 전원은 유지됐다. 칩 선택 라인이 Low로 유지됐다면 주기가 이어진다. */
void nor_chip_reboot(struct nor_chip *c);
/* 1 if a byte of [off, off + len) is write-protected now.
 * [off, off + len) 안에 현재 쓰기 보호된 바이트가 있으면 1이다. */
int nor_chip_protected(const struct nor_chip *c, uint32_t off, uint32_t len);
/* Protected range of the block protection bits, stored (volatile_too = 0) or in force.
 * 저장된 블록 보호 비트(volatile_too = 0) 또는 현재 적용 중인 비트가 보호하는 범위다. */
void nor_chip_range(const struct nor_chip *c, int volatile_too, uint32_t r[2]);
int nor_chip_busy(const struct nor_chip *c);
/* What nobody may do from now on, whatever the driver believes; each is a violation. lo == hi: every address may be written.
 * These always are: an address, or the extent of a command, behind the end of the chip, which the chip takes for one at its
 * start; an erase whose address is not on its unit.
 * 지금부터 드라이버가 어떻게 판단하든 금지되는 동작이다. 각각 위반으로 기록한다. lo == hi이면 모든 주소에 쓸 수 있다. 주소나
 * 명령 범위가 칩 끝을 넘어 칩이 시작 부분으로 해석하는 경우, 지우기 주소가 해당 단위에 정렬되지 않은 경우는 항상 위반이다. */
void nor_chip_forbid(struct nor_chip *c, uint32_t lo, uint32_t hi);     /* a program or an erase in [lo, hi)
     * [lo, hi) 범위의 프로그램 또는 지우기 */
void nor_chip_allow_sec(struct nor_chip *c, uint32_t registers);        /* a command to a security register whose bit is 0 here
     * 여기서 비트가 0인 보안 레지스터로 보내는 명령 */
/* One byte on one line, for a test that drives the pins itself.
 * 테스트에서 핀을 직접 구동할 때 라인 하나로 바이트 하나를 처리한다. */
uint8_t nor_chip_byte(struct nor_chip *c, uint8_t tx);

#endif /* NOR_CHIP_MODEL_H / NOR_CHIP_MODEL_H 헤더 가드 */
