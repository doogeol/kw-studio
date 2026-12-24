/* TEMPORARY stand-in for the header of driver dw_mshc: its data type, with an invented size. */
#ifndef DRV_DW_MSHC_H
#define DRV_DW_MSHC_H

#include <stdint.h>

struct dw_mshc_data {
    uint32_t state[2];
};

#endif /* DRV_DW_MSHC_H */
