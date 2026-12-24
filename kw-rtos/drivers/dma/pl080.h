/* TEMPORARY stand-in for the header of driver pl080: its data type, with an invented size. */
#ifndef DRV_PL080_H
#define DRV_PL080_H

#include <stdint.h>

struct pl080_data {
    uint32_t state[2];
};

#endif /* DRV_PL080_H */
