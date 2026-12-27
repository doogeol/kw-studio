#ifndef LABCLK_H
#define LABCLK_H

#include <kw/drv_os.h>
#include <kw/dtcfg/labclk.h>

struct labclk_data {
    kw_drv_spin_t lock;
    uint8_t users;
};
#endif
