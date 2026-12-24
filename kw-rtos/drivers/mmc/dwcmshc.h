/* TEMPORARY stand-in for the header of driver dwcmshc: its data type, with an invented size. */
#ifndef DRV_DWCMSHC_H
#define DRV_DWCMSHC_H

#include <stdint.h>

struct dwcmshc_data {
    uint32_t state[2];
};

#endif /* DRV_DWCMSHC_H */
