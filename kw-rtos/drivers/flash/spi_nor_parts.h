/* SPI NOR flash: what the makers do differently, as data, and the arithmetic of protected ranges. Private to the driver and
 * to the file nor_parts.c of a board.
 *
 * A PART is an ID with a number (KW_NOR_* of kw/dt-bindings/spi_nor.h); a FAMILY is everything that the driver does
 * differently for a group of parts. An entry is written only from a data sheet that was read.
 *
 * A board with a chip that is not in the table of the driver has a file boards/<board>/nor_parts.c:
 *
 *     #include "flash/spi_nor_parts.h"
 *     const struct spi_nor_part kw_board_nor_parts[] = { { { 0xAA, 0xBB, 0x17 }, 0xC0, NOR_FAMILY_BOARD | 0, 0 } };
 *     const uint32_t kw_board_nor_nparts = 1;
 *     const struct spi_nor_family kw_board_nor_families[] = { { .sr = NOR_QE_31H, ... } };
 * SPI NOR 플래시의 제조사별 차이를 데이터로 정리하고 보호 범위를 계산한다. 드라이버와 보드의 nor_parts.c에서만 사용한다.
 * PART는 번호(kw/dt-bindings/spi_nor.h의 KW_NOR_*)가 붙은 ID다. FAMILY는 한 부품군에서 드라이버가 다르게 처리하는 내용을 모두
 * 담는다. 데이터시트를 직접 확인한 항목만 기록한다. 드라이버 표에 없는 칩을 쓰는 보드는 boards/<board>/nor_parts.c에 다음과
 * 같이 정의한다. #include "flash/spi_nor_parts.h" const struct spi_nor_part kw_board_nor_parts[] = { { { 0xAA, 0xBB, 0x17 },
 * 0xC0, NOR_FAMILY_BOARD | 0, 0 } }; const uint32_t kw_board_nor_nparts = 1; const struct spi_nor_family
 * kw_board_nor_families[] = { { .sr = NOR_QE_31H, ... } }; */
#ifndef DRV_SPI_NOR_PARTS_H
#define DRV_SPI_NOR_PARTS_H

#include <stdint.h>
#include <kw/dt-bindings/spi_nor.h>

/* ---- families -------------------------------------------------------------------------------------
 * 제품군 */
/* 16 bytes. All zero: a chip without anything special, on one line.
 * 16바이트. 모두 0이면 특수 기능 없이 선 하나를 쓰는 칩이다. */
struct spi_nor_family {
    uint8_t sr;         /* NOR_QE_* | NOR_R3_* | NOR_DC_*: how the status registers are written
                         * NOR_QE_* | NOR_R3_* | NOR_DC_*는 상태 레지스터를 쓰는 방법이다. */
    uint8_t prot;       /* NOR_P_*: protected range and signs of failure; 0: no protection; and without a
                         * quad enable bit only status register 1 is ever read
                         * NOR_P_*는 보호 범위와 실패 표시다. 0이면 보호 기능이 없다. 4선 허용 비트가 없으면 상태 레지스터 1만
                         * 읽는다. */
    uint8_t units;      /* NOR_U_*: individual locks / NOR_U_*는 개별 잠금이다. */
    uint8_t seal;       /* NOR_L_*: locks of the status registers / NOR_L_*는 상태 레지스터 잠금이다. */
    uint8_t sec;        /* NOR_SEC(): security registers / NOR_SEC()는 보안 레지스터를 나타낸다. */
    uint8_t sec2;       /* chip address of security register 0 >> 12 | (bit of its lock in SR2) << 4
                         * 보안 레지스터 0의 칩 주소 >> 12 | (SR2의 잠금 비트 번호) << 4 */
    uint8_t misc;       /* NOR_M_* | (bytes of the unique ID / 8) / NOR_M_* | (고유 ID 바이트 수 / 8) */
    uint8_t guard[3];   /* bits of register 1, 2 (Macronix: CR) and 3 that kw_flash_sreg() never changes. Those of the first
                         * two are also the bits that must read as remembered before anything is written
                         * 레지스터 1, 2(Macronix는 CR), 3에서 kw_flash_sreg()가 절대 바꾸지 않는 비트다. 앞 두 레지스터의 해당
                         * 비트는 쓰기 전에 읽은 값이 기억해 둔 값과 일치해야 한다. */
    uint8_t t_w, t_pp;  /* longest status write and page program, ms / 상태 쓰기와 페이지 프로그램의 최대 시간(ms) */
    uint8_t t_4k;       /* longest 4 KiB erase, 10 ms / 4 KiB 지우기의 최대 시간(10 ms 단위) */
    uint8_t t_64k;      /* longest 64 KiB erase, 100 ms; all four at the worst temperature grade of the data sheet
                         * 64 KiB 지우기의 최대 시간(100 ms 단위). 네 값 모두 데이터시트에서 가장 불리한 온도 등급 기준이다. */
    uint8_t mhz;        /* highest clock of 0Bh and of the commands, / 0Bh와 명령의 최대 클록 */
    uint8_t mhz4;       /* of 3Bh, 6Bh and EBh with the default number of dummy clocks, 0: the chip lacks
                         * them; both at the lowest supply voltage
                         * 기본 더미 클록 수를 쓸 때 3Bh, 6Bh, EBh의 최대 클록. 0이면 칩이 지원하지 않는다. 두 값 모두 최저
                         * 공급 전압 기준이다. */
};

/* sr: where the quad enable bit is, and how registers 1 and 2 are written.
 * sr은 4선 허용 비트 위치와 레지스터 1, 2의 쓰기 방법을 나타낸다. */
#define NOR_QE_NONE     0x00u   /* no quad enable bit known: never four lines
                                 * 4선 허용 비트가 알려지지 않아 4선을 쓰지 않는다. */
#define NOR_QE_S1B6     0x01u   /* Macronix: SR1 bit 6. SR1 alone: 01h + 1 byte; CR (read by 15h): 01h + SR1 + CR
                                 * Macronix는 SR1 비트 6이다. SR1만 쓸 때는 01h + 1바이트, CR(15h로 읽음)은 01h + SR1 + CR을
                                 * 쓴다. */
#define NOR_QE_31H      0x02u   /* SR2 bit 1. SR1: 01h + 1 byte; SR2: 31h. Puya clears bits of SR2 at the 01h
                                 * SR2 비트 1이다. SR1에는 01h + 1바이트, SR2에는 31h를 쓴다. Puya는 01h에서 SR2의 비트들을
                                 * 지운다. */
#define NOR_QE_01W      0x03u   /* SR2 bit 1. Always 01h + SR1 + SR2: one byte would clear SR2
                                 * SR2 비트 1이다. 1바이트만 쓰면 SR2가 지워지므로 항상 01h + SR1 + SR2를 쓴다. */
#define NOR_QE_MASK     0x03u
/* sr: the third register.
 * sr의 세 번째 레지스터 설정 */
#define NOR_R3_NONE     0x00u
#define NOR_R3_11H      0x04u   /* read by 15h, written by 11h / 15h로 읽고 11h로 쓴다. */
#define NOR_R3_31H      0x08u   /* read by 15h, written by 31h (P25Q16H) / 15h로 읽고 31h로 쓴다(P25Q16H). */
#define NOR_R3_CR2      0x0Cu   /* second byte of 15h, third byte of 01h (MX25R)
                                 * 15h의 두 번째 바이트와 01h의 세 번째 바이트(MX25R) */
#define NOR_R3_MASK     0x0Cu
/* sr: a NON-VOLATILE bit that changes the number of dummy clocks of EBh, which is not used while it is set.
 * sr에서 EBh의 더미 클록 수를 바꾸는 비휘발성 비트다. 이 비트가 켜져 있으면 EBh를 쓰지 않는다. */
#define NOR_DC_SR2      0x10u   /* SR2 bit 4 (GD25Q16E) / SR2의 비트 4(GD25Q16E) */
#define NOR_DC_SR3      0x20u   /* SR3 bit 0 (GD25Q32E, 64E, 128E, 64H) / SR3의 비트 0(GD25Q32E, 64E, 128E, 64H) */
/* prot
 * prot 설정 */
#define NOR_P_A         0x01u   /* ranges by rule A: 3 bits, top or bottom, steps of 4 KiB, complement
                                 * 규칙 A의 범위는 3비트, 상단 또는 하단, 4 KiB 단위, 여집합으로 정한다. */
#define NOR_P_B         0x02u   /* rule B: 4 bits, steps of 64 KiB; the bottom bit (CR bit 3) can be set once
                                 * 규칙 B는 4비트, 64 KiB 단위다. 하단 선택 비트(CR 비트 3)는 한 번만 설정할 수 있다. */
#define NOR_P_VOL       0x04u   /* 50h: a status write that lasts until the next reset
                                 * 50h는 다음 리셋까지 유지되는 상태 쓰기다. */
#define NOR_P_FAIL2     0x08u   /* SR2 bit 2 after a program or erase: it failed
                                 * 프로그램 또는 지우기 뒤 SR2 비트 2가 켜져 있으면 실패다. */
#define NOR_P_FAILB     0x10u   /* 2Bh bits 5 and 6: it failed / 2Bh의 비트 5와 6은 실패를 표시한다. */
/* units
 * units 설정 */
#define NOR_U_WPS       0x01u   /* SR3 bit 2 selects them: 36h, 39h, 3Dh, 7Eh, 98h
                                 * SR3 비트 2로 36h, 39h, 3Dh, 7Eh, 98h를 선택한다. */
#define NOR_U_DPB       0x02u   /* after 68h (2Bh bit 7 = 1): E0h and E1h with FOUR address bytes, 7Eh, 98h
                                 * 68h 뒤(2Bh 비트 7 = 1)에 주소 4바이트를 쓰는 E0h와 E1h, 그리고 7Eh, 98h를 쓴다. */
/* seal
 * seal 설정 */
#define NOR_L_SRL       0x01u   /* until power-off: SR2 bit 0 / SR2 비트 0으로 전원을 끌 때까지 잠근다. */
#define NOR_L_SRP       0x02u   /* until power-off: SR2 bit 0 = 1 with SR1 bit 7 = 0; cleared first, because 1, 1 is for ever
                                 * SR1 비트 7 = 0인 상태에서 SR2 비트 0 = 1이면 전원을 끌 때까지 잠긴다. 1, 1이면 영구
                                 * 잠금이므로 먼저 지운다. */
#define NOR_L_PERM      0x04u   /* for ever: SR1 bit 7, then SR2 bit 0 / 영구 잠금은 SR1 비트 7, SR2 비트 0 순으로 설정한다. */
/* sec: form, number of registers (0 to 3), log2 of their size
 * sec는 형식, 레지스터 수(0~3), 크기의 log2 값이다. */
#define NOR_SEC_REGS    0x01u   /* 48h, 42h, 44h / 48h, 42h, 44h 명령 */
#define NOR_SEC_OTP     0x02u   /* a mode of the chip: B1h, C1h; lock 2Fh / 칩의 한 모드다. B1h, C1h를 쓰며 잠금은 2Fh다. */
#define NOR_SEC(form, n, lg) ((uint8_t)((form) | (n) << 2 | (lg) << 4))
/* misc
 * misc 설정 */
#define NOR_M_PP38      0x04u   /* quad program 38h (address on four lines, too) instead of 32h
                                 * 4선 프로그램에는 32h 대신 38h를 쓴다. 주소도 4선으로 보낸다. */
#define NOR_M_PAGE      0x08u   /* 81h erases 256 bytes / 81h로 256바이트를 지운다. */
#define NOR_M_FASTCE    0x10u   /* C7h (erase the whole chip) ends within one second / C7h(칩 전체 지우기)는 1초 안에 끝난다. */
#define NOR_M_DP        0x20u   /* register 3 bit 7 is non-volatile and makes 81h erase 512 bytes: no 81h while it is set
                                 * 레지스터 3의 비트 7은 비휘발성이며 81h의 지우기 크기를 512바이트로 바꾼다. 이 비트가 켜져
                                 * 있으면 81h를 쓰지 않는다. */

/* ---- parts ----------------------------------------------------------------------------------------
 * 부품 */
struct spi_nor_part {   /* 6 bytes / 6바이트 */
    uint8_t id[3];
    uint8_t part;       /* KW_NOR_* / KW_NOR_* 값 */
    uint8_t family;     /* number in the table of the driver, or NOR_FAMILY_BOARD | index in kw_board_nor_families[]
                         * 드라이버 표의 번호 또는 NOR_FAMILY_BOARD | kw_board_nor_families[]의 인덱스 */
    uint8_t flags;      /* NOR_PF_* / NOR_PF_* 값 */
};
#define NOR_FAMILY_BOARD 0x80u
#define NOR_PF_SHARED_ID 0x01u  /* other parts have the same ID / 같은 ID를 쓰는 다른 부품이 있다. */
#define NOR_PF_SUBSET    0x02u  /* the entry to take for that ID when nobody names the part
                                 * 부품을 지정하지 않았을 때 이 ID에 사용할 항목 */

/* Parts of the board, searched before those of the driver; numbers 0xC0 to 0xFF. Empty unless the board defines all three.
 * 드라이버 부품보다 먼저 찾는 보드 부품이다. 번호는 0xC0~0xFF다. 보드에서 세 가지를 모두 정의하지 않으면 비어 있다. */
extern const struct spi_nor_part kw_board_nor_parts[];
extern const uint32_t kw_board_nor_nparts;
extern const struct spi_nor_family kw_board_nor_families[];

/* Entry for the part with this number (KW_NOR_*), or with part = 0 for this ID; NULL: none. The caller compares the ID of an
 * entry that was found by its number. Any context.
 * 이 번호(KW_NOR_*)의 부품 항목을 찾는다. part = 0이면 ID로 찾는다. 없으면 NULL이다. 번호로 찾은 항목의 ID는 호출자가
 * 비교한다. 모든 실행 문맥에서 호출할 수 있다. */
const struct spi_nor_part *spi_nor_find_part(const uint8_t id[3], uint32_t part);
/* The family of an entry. Any context.
 * 항목이 속한 제품군. 모든 실행 문맥에서 호출할 수 있다. */
const struct spi_nor_family *spi_nor_family_of(const struct spi_nor_part *p);

/* ---- ranges of the block protection bits -----------------------------------------------------------
 * 블록 보호 비트의 범위 */
/* Rule A and rule B put the same thing into different register bits. Here it is a CODE: bits 3 to 0 the number n of the
 * protection field, bit 4 from the bottom of the chip, bit 5 steps of 4 KiB, bit 6 complement. Rule B has n and bit 4.
 * 규칙 A와 규칙 B는 같은 정보를 서로 다른 레지스터 비트에 저장한다. 여기서는 하나의 코드로 나타낸다. 비트 3~0은 보호 필드의 수
 * n, 비트 4는 칩 하단부터 시작, 비트 5는 4 KiB 단위, 비트 6은 여집합이다. 규칙 B에는 n과 비트 4만 있다. */
#define NOR_C_BOTTOM    0x10u
#define NOR_C_4K        0x20u
#define NOR_C_CMP       0x40u

/* Range that a code protects on a chip of `size` bytes: [r[0], r[1]), 0, 0 for none. rule_b: 0 rule A, 1 rule B.
 * `size`바이트 칩에서 코드가 보호하는 범위는 [r[0], r[1])이며 없으면 0, 0이다. rule_b가 0이면 규칙 A, 1이면 규칙 B다. */
void spi_nor_bp_range(uint32_t size, uint32_t rule_b, uint32_t code, uint32_t r[2]);
/* The code whose range is exactly want, or a negative number. got: that range, else the smallest one that contains want.
 * bottom: rule B only: NOR_C_BOTTOM or 0, the state of the bit that this function must not ask to change.
 * 보호 범위가 want와 정확히 일치하는 코드 또는 음수를 반환한다. got에는 해당 범위를 넣고 일치하지 않으면 want를 포함하는 최소
 * 범위를 넣는다. bottom은 규칙 B에서만 쓰며 이 함수가 변경을 요청하면 안 되는 비트의 상태(NOR_C_BOTTOM 또는 0)다. */
int spi_nor_bp_find(uint32_t size, uint32_t rule_b, uint32_t bottom, const uint32_t want[2], uint32_t got[2]);

#endif /* DRV_SPI_NOR_PARTS_H / DRV_SPI_NOR_PARTS_H 헤더 가드 끝 */
