/* Model of a common kind of chip on an I2C bus: 256 registers of 8 bits. The first byte written after the address is the
 * register pointer, further bytes go into the registers from there on; a read delivers the registers from the pointer on.
 * The pointer stays between transfers. It has no registers on the system bus: it hangs on an I2C controller model. */
#ifndef I2C_REGDEV_MODEL_H
#define I2C_REGDEV_MODEL_H

#include "xi2c_model.h"

struct i2c_regdev_model {
    struct i2c_target bus;              /* first: what the bus calls; bus.stretch_us: SCL is held that long in every byte */
    uint8_t addr;
    uint8_t ptr;
    uint8_t count;                      /* bytes written since START */
    uint8_t absent;                     /* 1: does not acknowledge its address */
    uint32_t nack_at;                   /* data byte + 1 that it refuses, counted from the START; 0: none */
    uint32_t stops;                     /* STOPs of exchanges with this chip */
    uint8_t addressed;
    uint8_t reg[256];
};
extern const struct kw_sim_model_desc i2c_regdev_model_desc;    /* neither registers nor a tick */
/* cfg->param[0]: 7-bit address; cfg->param[1]: stretch_us. All registers are 0. env is not used. */
void i2c_regdev_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

#endif /* I2C_REGDEV_MODEL_H */
