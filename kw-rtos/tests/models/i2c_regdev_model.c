/* Model of a chip with 256 registers on an I2C bus, see i2c_regdev_model.h.
 * I2C 버스에 연결된 레지스터 256개짜리 칩의 모델이다. i2c_regdev_model.h를 참고한다. */
#include <string.h>
#include "i2c_regdev_model.h"

static int start(struct i2c_target *t, uint8_t addr, int read)
{
    struct i2c_regdev_model *m = (struct i2c_regdev_model *)(void *)t;

    (void)read;
    m->addressed = addr == m->addr && !m->absent;
    m->count = 0;
    return m->addressed;
}

static int write_byte(struct i2c_target *t, uint8_t byte)
{
    struct i2c_regdev_model *m = (struct i2c_regdev_model *)(void *)t;

    if (m->nack_at != 0u && m->count + 1u == m->nack_at)
        return 0;
    if (m->count++ == 0u)
        m->ptr = byte;
    else
        m->reg[m->ptr++] = byte;
    if (m->count == 255u)
        m->count = 254;                 /* only "the first or a later one" matters from here on
                                         * 여기부터는 첫 번째인지 그 이후인지만 구분하면 된다. */
    return 1;
}

static uint8_t read_byte(struct i2c_target *t)
{
    struct i2c_regdev_model *m = (struct i2c_regdev_model *)(void *)t;

    return m->reg[m->ptr++];
}

static void stop(struct i2c_target *t)
{
    struct i2c_regdev_model *m = (struct i2c_regdev_model *)(void *)t;

    m->stops += m->addressed;
    m->addressed = 0;
}

void i2c_regdev_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg)
{
    struct i2c_regdev_model *m = model;

    (void)env;
    memset(m, 0, sizeof *m);
    m->bus = (struct i2c_target){ start, write_byte, read_byte, stop, cfg->param[1] };
    m->addr = (uint8_t)cfg->param[0];
}

const struct kw_sim_model_desc i2c_regdev_model_desc = {
    "i2c_regdev", sizeof(struct i2c_regdev_model), NULL, i2c_regdev_model_init
};
