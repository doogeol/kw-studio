/* What tests/emu/kernel/drv_hw.py needs besides the models of tests/models: a flash chip that brings its own memory, and
 * the parts of the models that a script cannot reach by their structures.
 * tests/emu/kernel/drv_hw.py가 tests/models의 모델 외에 필요로 하는 부분이다. 자체 메모리가 있는 플래시 칩과 스크립트가
 * 구조체로 접근할 수 없는 모델 부분을 제공한다. */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "clk_reg_model.h"
#include "nor_chip_model.h"
#include "spi_plain_model.h"
#include "xtimer_model.h"
#include "xwdt_model.h"

/* cfg->param[0]: index into nor_chip_parts[]; param[1]: microseconds for the erase of 4 KiB, param[2] for a page, 0: those of
 * the data sheet.
 * cfg->param[0]은 nor_chip_parts[]의 인덱스다. param[1]은 4 KiB를 지우는 시간, param[2]는 페이지 하나에 걸리는 시간이며 단위는
 * 마이크로초다. 0이면 데이터시트 값을 쓴다. */
static void board_nor_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct kw_sim_model_cfg with = *cfg;
    struct nor_chip *c = model;

    with.link[0] = malloc(1u << 24);            /* for the life of the process: one run
                                                 * 한 번 실행하는 프로세스의 수명 동안 유지한다. */
    if (with.link[0] == NULL)
        abort();
    with.param[1] = 0;
    nor_chip_init(c, env, &with);
    if (cfg->param[1] != 0u)
        c->t_4k = cfg->param[1];
    if (cfg->param[2] != 0u)
        c->t_pp = cfg->param[2];
}
const struct kw_sim_model_desc board_nor_model_desc = { "board_nor", sizeof(struct nor_chip), NULL, board_nor_init };

/* The device without a driver at chip select 1: behind the first byte it says EFh, 40h, 16h, as a flash does that is asked for its ID.
 * 칩 선택 1에 있는 드라이버 없는 장치다. 플래시가 ID 요청에 응답하듯 첫 바이트 뒤에 EFh, 40h, 16h를 보낸다. */
static void board_plain_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    (void)env; (void)cfg;
    spi_plain_init(model, (const uint8_t[8]){ 0xFF, 0xEF, 0x40, 0x16 });
}
const struct kw_sim_model_desc board_plain_model_desc = { "board_plain", sizeof(struct spi_plain), NULL, board_plain_init };

/* Bytes of the array, whatever the chip is doing.
 * 칩의 동작과 관계없이 배열의 바이트를 읽는다. */
void drv_hw_nor_peek(const struct nor_chip *c, uint32_t off, uint8_t *to, uint32_t n) { memcpy(to, c->mem + off, n); }
/* How often the chip has got this command.
 * 칩이 이 명령을 받은 횟수 */
uint32_t drv_hw_nor_count(const struct nor_chip *c, uint32_t opcode) { return c->count[opcode & 0xFFu]; }
/* All ones from now on: no chip is fitted any more.
 * 이제부터 모두 1이다. 더 이상 칩이 장착돼 있지 않다. */
void drv_hw_nor_remove(struct nor_chip *c) { c->absent = 1; }
/* Resets that the watchdog has caused, and right feeds.
 * 워치독이 일으킨 리셋과 정상적으로 갱신한 횟수 */
uint32_t drv_hw_timer_matches(const struct xtimer_model *t) { return t->matches; }
uint32_t drv_hw_wdt_expired(const struct xwdt_model *w) { return w->expired; }
uint32_t drv_hw_wdt_feeds(const struct xwdt_model *w) { return w->feeds; }
/* Number of the bit that says whether a gate is open, counted from the start of the model of the clock controller.
 * 클록 컨트롤러 모델의 시작점부터 센 게이트 열림 여부 비트 번호다. */
uint32_t drv_hw_gate_bit(uint32_t off, uint32_t bit)
{
    return (uint32_t)(8u * offsetof(struct clk_reg_model, reg)) + 8u * off + bit;
}
