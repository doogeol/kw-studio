/* TEMPORARY stand-in for the header of driver xuart: its data type, with an invented size. */
#ifndef DRV_XUART_H
#define DRV_XUART_H

#include <stdint.h>

struct xuart_data {
    uint32_t state[2];
};

#endif /* DRV_XUART_H */
