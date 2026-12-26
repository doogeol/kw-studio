/* What tests/emu/kernel/drv_hw.py needs besides the models of tests/models: a flash chip that brings its own memory, and
 * the parts of the models that a script cannot reach by their structures. */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "clk_reg_model.h"
#include "nor_chip_model.h"
#include "spi_plain_model.h"
#include "xwdt_model.h"

/* cfg->param[0]: index into nor_chip_parts[]; param[1]: microseconds for the erase of 4 KiB, param[2] for a page, 0: those of
 * the data sheet. */
static void board_nor_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct kw_sim_model_cfg with = *cfg;
    struct nor_chip *c = model;

    with.link[0] = malloc(1u << 24);            /* for the life of the process: one run */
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

/* The device without a driver at chip select 1: behind the first byte it says EFh, 40h, 16h, as a flash does that is asked for its ID. */
static void board_plain_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    (void)env; (void)cfg;
    spi_plain_init(model, (const uint8_t[8]){ 0xFF, 0xEF, 0x40, 0x16 });
}
const struct kw_sim_model_desc board_plain_model_desc = { "board_plain", sizeof(struct spi_plain), NULL, board_plain_init };

/* Bytes of the array, whatever the chip is doing. */
void drv_hw_nor_peek(const struct nor_chip *c, uint32_t off, uint8_t *to, uint32_t n) { memcpy(to, c->mem + off, n); }
/* How often the chip has got this command. */
uint32_t drv_hw_nor_count(const struct nor_chip *c, uint32_t opcode) { return c->count[opcode & 0xFFu]; }
/* All ones from now on: no chip is fitted any more. */
void drv_hw_nor_remove(struct nor_chip *c) { c->absent = 1; }
/* Resets that the watchdog has caused, and right feeds. */
uint32_t drv_hw_wdt_expired(const struct xwdt_model *w) { return w->expired; }
uint32_t drv_hw_wdt_feeds(const struct xwdt_model *w) { return w->feeds; }
/* Number of the bit that says whether a gate is open, counted from the start of the model of the clock controller. */
uint32_t drv_hw_gate_bit(uint32_t off, uint32_t bit)
{
    return (uint32_t)(8u * offsetof(struct clk_reg_model, reg)) + 8u * off + bit;
}
