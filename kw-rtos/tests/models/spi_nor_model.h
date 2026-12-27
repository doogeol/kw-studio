/* Simulated SPI NOR flash chip of 256 KiB behind the callbacks of kw/spinor.h.
 *
 * Behaves like a real part where it matters to a driver and a file system: programming can only clear bits, needs a write
 * enable first and wraps inside a 256-byte page; erase works on whole 4 KiB sectors. It can also lose power in the middle of
 * a program or erase. It is never busy. The chips of the devicetree driver are in nor_chip_model.h.
 * kw/spinor.h의 콜백에 연결되는 256 KiB 모의 SPI NOR 플래시 칩이다. 드라이버와 파일 시스템에 중요한 동작은 실제 부품과 같다.
 * 프로그램은 비트를 지울 수만 있고 먼저 쓰기를 활성화해야 하며 256바이트 페이지 경계에서 페이지 처음으로 돌아간다. 지우기는 4
 * KiB 섹터 전체 단위로 한다. 프로그램이나 지우기 도중 전원이 끊길 수도 있다. 사용 중 상태는 되지 않는다. devicetree 드라이버용
 * 칩은 nor_chip_model.h에 있다. */
#ifndef SPI_NOR_MODEL_H
#define SPI_NOR_MODEL_H

#include <stdint.h>
#include "kw_sim_model.h"

#define NOR_SIZE (256u * 1024u)

struct norsim {
    uint8_t mem[NOR_SIZE];
    uint8_t cmd, wel, selected, present;
    uint8_t hdr[4];
    uint32_t n, addr;
    long ops_left;              /* program/erase operations until power fails / 전원이 끊길 때까지의 프로그램 및 지우기 횟수 */
    int dead;                   /* power is gone: the chip ignores everything / 전원이 끊겨 칩이 모든 요청을 무시한다. */
    uint32_t violations, programs, erases, max_page_run;
    uint32_t forbid_lo, forbid_hi;      /* norsim_forbid() / norsim_forbid() 설정 */
    const struct kw_sim_env *env;       /* set by the test behind norsim_reset(): a violation is also reported there. NULL: not
                                         * norsim_reset() 뒤에 테스트가 설정한다. 위반을 이곳에도 보고한다. NULL이면 보고하지
                                         * 않는다. */
};

/* The callbacks; ctx: a struct norsim.
 * 콜백이다. ctx는 struct norsim이다. */
void norsim_select(void *ctx, int on);
void norsim_xfer(void *ctx, const uint8_t *tx, uint8_t *rx, uint32_t len);
/* A new chip: erased, on the bus, with power for ever.
 * 지운 상태로 버스에 연결된 새 칩이다. 전원이 계속 공급된다. */
void norsim_reset(struct norsim *s);
/* No program and no erase may touch [lo, hi) from now on; lo == hi: all may. Violations: that; a program without write enable
 * or over bytes that are not erased; a command that names or reaches an address behind the end of the chip, which a real one
 * takes for one at its start; an erase address that is no multiple of 4 KiB.
 * 지금부터 [lo, hi)에는 프로그램과 지우기를 할 수 없다. lo == hi이면 전부 허용한다. 이 범위를 건드리거나 쓰기를 활성화하지
 * 않고 프로그램하거나 지우지 않은 바이트에 프로그램하면 위반이다. 명령이 칩 끝을 넘어 실제 칩에서 시작 부분으로 해석될 주소를
 * 지정하거나 그 주소까지 도달하는 경우, 지우기 주소가 4 KiB의 배수가 아닌 경우도 위반이다. */
void norsim_forbid(struct norsim *s, uint32_t lo, uint32_t hi);

#endif /* SPI_NOR_MODEL_H / SPI_NOR_MODEL_H 헤더 가드 */
