/* TEMPORARY stand-in for the header of driver xspi: its data type, with an invented size. */
#ifndef DRV_XSPI_H
#define DRV_XSPI_H

#include <stdint.h>

struct xspi_data {
    uint32_t state[2];
};

#endif /* DRV_XSPI_H */
