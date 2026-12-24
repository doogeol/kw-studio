/* TEMPORARY stand-in for the header of driver xi2c: its data type, with an invented size. */
#ifndef DRV_XI2C_H
#define DRV_XI2C_H

#include <stdint.h>

struct xi2c_data {
    uint32_t state[2];
};

#endif /* DRV_XI2C_H */
